#include "backup_pack.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace Zalos::Core::Backup {

namespace {

constexpr int kSyncEveryMs = 60000;

QString scratch(const Vault& vault, const char* name) {
    return QDir(vault.temp).filePath(QLatin1String(name));
}

Status removeObject(const Vault& vault, const QString& name) {
    const StoreResult result = vault.store.remove(name);
    return result.ok || result.category == StoreError::NotFound ? Status{} : storeStatus(result);
}

Status storeIndex(const Vault& vault, BackupIndex& index, const PackIndex& pack) {
    const QString object = QStringLiteral("i/") + randomObjectName();
    QFile plain(scratch(vault, "pack-index"));
    const QByteArray content = encodePackIndex(pack);
    if (!plain.open(QIODevice::WriteOnly) || plain.write(content) != content.size()) return {Cause::Local, {}};
    plain.close();
    const Status status = uploadSealed(vault, ObjectKind::PackIndex, object, plain.fileName());
    plain.remove();
    if (!status.ok()) return status;
    return index.addPackIndex(object, pack) ? Status{} : Status{Cause::Local, {}};
}

Status storePack(const Vault& vault, BackupIndex& index, const QString& path, PackIndex pack) {
    if (vault.cancelled()) return {Cause::Cancelled, {}};
    pack.pack = randomObjectName();
    pack.size = QFileInfo(path).size();
    if (!index.addPendingPack(pack.pack)) return {Cause::Local, {}};
    const StoreResult result = vault.store.put(QStringLiteral("p/") + pack.pack, path);
    QFile::remove(path);
    if (vault.cancelled()) return {Cause::Cancelled, {}};
    if (!result.ok) return storeStatus(result);
    return storeIndex(vault, index, pack);
}

Status copyKept(const Vault& vault, const QString& pack, QVector<PackedFile>* files, QString* path) {
    const QString old = scratch(vault, "old-pack");
    const StoreResult result = vault.store.get(QStringLiteral("p/") + pack, old);
    if (!result.ok) return storeStatus(result);
    QFile in(old);
    QFile out(scratch(vault, "pack"));
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) return {Cause::Local, {}};
    QVector<PackedFile> moved;
    for (const PackedFile& file : std::as_const(*files)) {
        const QByteArray content = in.seek(file.start) ? in.read(file.length) : QByteArray();
        if (content.size() != file.length) break;
        moved.append({file.name, out.pos(), file.length});
        if (out.write(content) != content.size()) return {Cause::Local, {}};
    }
    if (!out.flush()) return {Cause::Local, {}};
    in.remove();
    if (moved.size() != files->size()) return {};
    *files = moved;
    *path = out.fileName();
    return {};
}

}

QByteArray encodePackIndex(const PackIndex& index) {
    QJsonArray files;
    for (const PackedFile& file : index.files) files.append(QJsonArray{file.name, file.start, file.length});
    return QJsonDocument(QJsonObject{{"pack", index.pack}, {"size", index.size}, {"files", files}})
        .toJson(QJsonDocument::Compact);
}

std::optional<PackIndex> parsePackIndex(const QByteArray& json) {
    static const QRegularExpression packName(QStringLiteral("^[0-9a-f]{32}$"));
    static const QRegularExpression mediaName(QStringLiteral("^b/[0-9a-f]{2}/[0-9a-f]{64}$"));
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    PackIndex index{object.value(QLatin1String("pack")).toString(), object.value(QLatin1String("size")).toInteger(-1), {}};
    if (!packName.match(index.pack).hasMatch() || index.size < 0 || !object.value(QLatin1String("files")).isArray())
        return std::nullopt;
    const QJsonArray rows = object.value(QLatin1String("files")).toArray();
    for (const QJsonValue& row : rows) {
        const PackedFile file{row[0].toString(), row[1].toInteger(-1), row[2].toInteger(-1)};
        if (!mediaName.match(file.name).hasMatch() || file.start < 0 || file.length < 0
            || file.start > index.size - file.length)
            return std::nullopt;
        index.files.append(file);
    }
    return index;
}

Status syncPacks(const Vault& vault, BackupIndex& index, QSet<QString>* found) {
    QStringList listing;
    const StoreResult listed = vault.store.list({}, &listing);
    if (!listed.ok) return storeStatus(listed);
    const QSet<QString> objects(listing.begin(), listing.end());
    const QSet<QString> known = index.packIndexes();
    if (!index.forgetPackIndexes(known - objects)) return {Cause::Local, {}};

    static const QRegularExpression indexName(QStringLiteral("^i/[0-9a-f]{32}$"));
    const QString plain = scratch(vault, "pack-index");
    for (const QString& name : std::as_const(listing)) {
        if (known.contains(name) || !indexName.match(name).hasMatch()) continue;
        const Status status = downloadSealed(vault, ObjectKind::PackIndex, name, plain);
        if (status.cause == Cause::Damaged || status.cause == Cause::NothingFound || status.cause == Cause::NewerFormat)
            continue;
        if (!status.ok()) return status;
        QFile file(plain);
        if (!file.open(QIODevice::ReadOnly)) return {Cause::Local, {}};
        const std::optional<PackIndex> parsed = parsePackIndex(file.readAll());
        file.remove();
        if (parsed && !index.addPackIndex(name, *parsed)) return {Cause::Local, {}};
    }

    const QSet<QString> indexed = index.indexedPacks();
    const QSet<QString> pending = index.pendingPacks();
    for (const QString& pack : pending) {
        const QString name = QStringLiteral("p/") + pack;
        if (!indexed.contains(pack) && objects.contains(name)) {
            const Status status = removeObject(vault, name);
            if (!status.ok()) return status;
        }
        if (!index.forgetPendingPack(pack)) return {Cause::Local, {}};
    }
    if (found) *found = objects;
    return {};
}

Status uploadPack(const Vault& vault, BackupIndex& index, const QVector<MediaFile>& files, QSet<QString>* stored) {
    QFile out(scratch(vault, "pack"));
    if (!out.open(QIODevice::WriteOnly)) return {Cause::Local, {}};
    const QString sealed = scratch(vault, "sealed");
    PackIndex pack;
    QSet<QString> hashes;
    for (const MediaFile& file : files) {
        if (vault.cancelled()) return {Cause::Cancelled, {}};
        const QString name = mediaObjectName(vault.master, file.hash);
        if (sealFile(vault.master, ObjectKind::Media, name, file.path, sealed) != SealResult::Ok) {
            if (!QFile::exists(file.path)) continue;
            return {Cause::Local, {}};
        }
        QFile part(sealed);
        if (!part.open(QIODevice::ReadOnly)) return {Cause::Local, {}};
        const QByteArray content = part.readAll();
        part.remove();
        pack.files.append({name, out.pos(), content.size()});
        if (out.write(content) != content.size()) return {Cause::Local, {}};
        hashes.insert(file.hash);
    }
    if (!out.flush()) return {Cause::Local, {}};
    out.close();
    if (pack.files.isEmpty()) return {};
    const Status status = storePack(vault, index, out.fileName(), pack);
    if (status.ok()) *stored += hashes;
    return status;
}

Status removeFromPacks(const Vault& vault, BackupIndex& index, const QSet<QString>& objects, const QSet<QString>& names,
                       const std::function<void(double)>& progress) {
    Status status;
    QSet<QString> packs;
    for (const QString& name : names) {
        const QVector<PackSlice> slices = index.packSlices(name);
        for (const PackSlice& slice : slices) {
            if (objects.contains(QStringLiteral("p/") + slice.pack)) packs.insert(slice.pack);
        }
    }
    qsizetype done = 0;
    for (const QString& pack : std::as_const(packs)) {
        if (vault.cancelled()) return {Cause::Cancelled, {}};
        progress(double(done++) / double(packs.size()));
        const QStringList old = index.indexesOf(pack);
        PackIndex kept = index.packContents(pack);
        kept.files.removeIf([&names](const PackedFile& file) { return names.contains(file.name); });
        qint64 bytes = 0;
        for (const PackedFile& file : std::as_const(kept.files)) bytes += file.length;

        QString smaller;
        if (!kept.files.isEmpty() && bytes * 2 < kept.size) {
            status = copyKept(vault, pack, &kept.files, &smaller);
            if (!status.ok()) return status;
        }
        const bool stays = !kept.files.isEmpty() && smaller.isEmpty();
        if (stays) status = storeIndex(vault, index, kept);
        else if (!smaller.isEmpty()) status = storePack(vault, index, smaller, kept);
        if (!status.ok()) return status;

        if (!stays && !index.addPendingPack(pack)) return {Cause::Local, {}};
        for (const QString& object : old) {
            status = removeObject(vault, object);
            if (!status.ok()) return status;
            if (!index.forgetPackIndexes({object})) return {Cause::Local, {}};
        }
        if (stays) continue;
        status = removeObject(vault, QStringLiteral("p/") + pack);
        if (!status.ok()) return status;
        if (!index.forgetPendingPack(pack)) return {Cause::Local, {}};
    }
    return {};
}

Status downloadMedia(const Vault& vault, BackupIndex& index, const QString& hash, const QString& plainPath,
                     QDeadlineTimer* nextSync) {
    const QString name = mediaObjectName(vault.master, hash);
    for (bool synced = false;; synced = true) {
        const QVector<PackSlice> slices = index.packSlices(name);
        for (const PackSlice& slice : slices) {
            if (vault.cancelled()) return {Cause::Cancelled, {}};
            const QString sealed = scratch(vault, "slice");
            const StoreResult result =
                vault.store.getRange(QStringLiteral("p/") + slice.pack, slice.start, slice.length, sealed);
            if (vault.cancelled()) return {Cause::Cancelled, {}};
            if (result.category == StoreError::NotFound) continue;
            if (!result.ok) return storeStatus(result);
            return openSealed(vault, ObjectKind::Media, name, sealed, plainPath);
        }
        Status status = downloadSealed(vault, ObjectKind::Media, name, plainPath);
        if (status.cause != Cause::NothingFound || synced) return status;
        if (nextSync && !nextSync->hasExpired()) return slices.isEmpty() ? status : Status{Cause::Store, {}};
        status = syncPacks(vault, index);
        if (!status.ok()) return status;
        if (nextSync) nextSync->setRemainingTime(kSyncEveryMs);
    }
}

}
