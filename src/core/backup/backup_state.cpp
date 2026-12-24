#include "backup_state.h"

#include "seal.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace Zalos::Core::Backup {

namespace {

QString statePath(const QString& directory) {
    return QDir(directory).filePath(QStringLiteral("state.json"));
}

QJsonArray toArray(const QSet<QString>& ids) {
    QJsonArray out;
    for (const QString& id : ids) out.append(id);
    return out;
}

QSet<QString> toSet(const QJsonValue& value) {
    QSet<QString> out;
    for (const QJsonValue& id : value.toArray()) out.insert(id.toString());
    return out;
}

}

AccountState loadState(const QString& directory) {
    AccountState state;
    QFile file(statePath(directory));
    const QJsonObject root = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    const QJsonObject store = root.value("store").toObject();
    state.configured = root.value("configured").toBool();
    state.store = {store.value("endpoint").toString(), store.value("region").toString(), store.value("bucket").toString(),
                   store.value("prefix").toString(), store.value("accessKey").toString(),
                   store.value("pathStyle").toBool(true), store.value("allowPlainHttp").toBool()};
    state.machine = root.value("machine").toString();
    state.writer = {root.value("lastSeq").toInteger(), root.value("lastNonce").toString(), root.value("pendingSeq").toInteger(),
                    root.value("pendingNonce").toString()};
    state.hidden = toSet(root.value("hidden"));
    state.purge = toSet(root.value("purge"));
    state.keep = toSet(root.value("keep"));
    state.lastSuccess = root.value("lastSuccess").toInteger();
    state.nextExpiry = root.value("nextExpiry").toInteger();
    state.messages = root.value("messages").toInt();
    state.collectPending = root.value("collectPending").toBool();
    if (state.machine.isEmpty()) takeNewMachine(state);
    return state;
}

bool saveState(const QString& directory, const AccountState& state) {
    if (!makePrivateDir(directory)) return false;
    const QJsonObject store{{"endpoint", state.store.endpoint}, {"region", state.store.region},
                            {"bucket", state.store.bucket}, {"prefix", state.store.prefix},
                            {"accessKey", state.store.accessKey}, {"pathStyle", state.store.pathStyle},
                            {"allowPlainHttp", state.store.allowPlainHttp}};
    const QByteArray json = QJsonDocument(QJsonObject{
        {"configured", state.configured}, {"store", store}, {"machine", state.machine},
        {"lastSeq", state.writer.lastSeq}, {"lastNonce", state.writer.lastNonce},
        {"pendingSeq", state.writer.pendingSeq}, {"pendingNonce", state.writer.pendingNonce},
        {"hidden", toArray(state.hidden)}, {"purge", toArray(state.purge)}, {"keep", toArray(state.keep)},
        {"lastSuccess", state.lastSuccess}, {"nextExpiry", state.nextExpiry}, {"messages", state.messages},
        {"collectPending", state.collectPending}}).toJson(QJsonDocument::Compact);
    QSaveFile file(statePath(directory));
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return file.write(json) == json.size() && file.commit();
}

void takeNewMachine(AccountState& state) {
    state.machine = randomObjectName();
    state.writer = {};
    state.lastSuccess = 0;
    state.messages = 0;
}

bool makePrivateDir(const QString& path) {
    return QDir().mkpath(path)
        && QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

bool emptyPrivateDir(const QString& path) {
    return QDir(path).removeRecursively() && makePrivateDir(path);
}

}
