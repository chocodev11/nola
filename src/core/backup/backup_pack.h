#pragma once

#include "backup_index.h"
#include "backup_media.h"

#include <QDeadlineTimer>

namespace Zalos::Core::Backup {

QByteArray encodePackIndex(const PackIndex& index);
std::optional<PackIndex> parsePackIndex(const QByteArray& json);

Status syncPacks(const Vault& vault, BackupIndex& index, QSet<QString>* found = nullptr);
Status uploadPack(const Vault& vault, BackupIndex& index, const QVector<MediaFile>& files, QSet<QString>* stored);
Status removeFromPacks(const Vault& vault, BackupIndex& index, const QSet<QString>& objects, const QSet<QString>& names,
                       const std::function<void(double)>& progress);
Status downloadMedia(const Vault& vault, BackupIndex& index, const QString& hash, const QString& plainPath,
                     QDeadlineTimer* nextSync = nullptr);

}
