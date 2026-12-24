#pragma once

#include "../db/sqlite_db.h"

#include <QSet>
#include <QString>

namespace Zalos::Core::Backup {

class BackupIndex {
public:
    explicit BackupIndex(const QString& path);

    bool isOpen() const { return m_db.isOpen(); }
    bool contains(const QString& object) const;
    bool add(const QString& object, const QString& segmentPath, const QString& tombstonesPath);
    bool stale(const QString& tombstonesPath, const QSet<QString>& excluded, qint64 now, QSet<QString>* objects);
    bool writeQuoteStubs(const QString& tombstonesPath, const QString& basePath, const QString& stubsPath);
    QSet<QString> objectsWith(const QString& convId) const;
    bool covers(const QString& object, const QString& other) const;
    bool keepOnly(const QSet<QString>& objects);
    int messageCount() const;
    qint64 nextExpiry() const;

private:
    Db::Database m_db;
};

}
