#include "backup_index.h"

#include "backup_state.h"
#include "segment.h"

#include <QFile>
#include <QFileInfo>
#include <QVariant>

namespace Zalos::Core::Backup {

namespace {

bool run(const Db::Database& db, const QString& sql, const QVariantList& values = {}) {
    Db::Query q(db);
    if (!q.prepare(sql)) return false;
    for (const QVariant& value : values) q.addBindValue(value);
    return q.exec();
}

class Attached {
public:
    Attached(const Db::Database& db, const QString& path, const QString& alias)
        : m_db(db), m_alias(alias), m_ok(!path.isEmpty() && run(db, QStringLiteral("ATTACH DATABASE ? AS %1;").arg(alias), {path})) {}
    ~Attached() {
        if (m_ok) run(m_db, QStringLiteral("DETACH DATABASE %1;").arg(m_alias));
    }
    Attached(const Attached&) = delete;
    Attached& operator=(const Attached&) = delete;
    explicit operator bool() const { return m_ok; }

private:
    const Db::Database& m_db;
    QString m_alias;
    bool m_ok;
};

const QString kQuoteByCli = QStringLiteral(
    "FROM seg.message_tombstones t JOIN main.clis c ON c.conv = t.conv_id AND c.msg = t.msg_id "
    "JOIN main.refs r ON r.conv = c.conv AND r.msg = c.cli");

}

BackupIndex::BackupIndex(const QString& path) {
    if (!makePrivateDir(QFileInfo(path).path())) return;
    m_db = Db::Database::open(path, Db::OpenMode::ReadWriteCreate);
    if (!m_db.isOpen()) return;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!m_db.execScript(QStringLiteral(
            "PRAGMA secure_delete = ON;"
            "CREATE TABLE IF NOT EXISTS objects (name TEXT PRIMARY KEY, expire INTEGER);"
            "CREATE TABLE IF NOT EXISTS refs (object TEXT, conv TEXT, msg TEXT, own INTEGER, PRIMARY KEY (conv, msg, object)) WITHOUT ROWID;"
            "CREATE INDEX IF NOT EXISTS refs_object ON refs(object);"
            "CREATE TABLE IF NOT EXISTS clis (object TEXT, conv TEXT, msg TEXT, cli TEXT);"
            "CREATE INDEX IF NOT EXISTS clis_msg ON clis(conv, msg);"
            "CREATE INDEX IF NOT EXISTS clis_object ON clis(object);"
            "CREATE TABLE IF NOT EXISTS applied (object TEXT, conv TEXT, msg TEXT, kind TEXT, "
            "PRIMARY KEY (object, conv, msg, kind)) WITHOUT ROWID;"
            "CREATE TEMP TABLE excluded (id TEXT PRIMARY KEY);"))) {
        m_db.close();
    }
}

bool BackupIndex::contains(const QString& object) const {
    Db::Query q(m_db);
    q.prepare(QStringLiteral("SELECT 1 FROM objects WHERE name = ?1;"));
    q.bindText(1, object);
    return q.exec() && q.next();
}

bool BackupIndex::add(const QString& object, const QString& segmentPath, const QString& tombstonesPath) {
    const Attached content(m_db, segmentPath, QStringLiteral("content"));
    const Attached tombstones(m_db, tombstonesPath, QStringLiteral("seg"));
    if (!content || !m_db.transaction()) return false;
    bool ok = run(m_db, QStringLiteral("INSERT OR REPLACE INTO objects SELECT ?, coalesce(min(expire_on), 0) "
                                       "FROM content.messages WHERE expire_on > 0;"), {object});
    for (const char* table : {"refs", "clis", "applied"}) {
        ok = ok && run(m_db, QStringLiteral("DELETE FROM main.%1 WHERE object = ?;").arg(QLatin1String(table)), {object});
    }
    for (const char* select : {"conv_id, id, 1 FROM content.messages",
                               "conv_id, quote_msg_id, 0 FROM content.messages WHERE quote_msg_id NOT IN ('', '0')",
                               "id, '', 0 FROM content.conversations", "id, '', 0 FROM content.profiles",
                               "conv_id, '', 0 FROM content.read_points", "conv_id, '', 0 FROM content.message_tombstones"}) {
        ok = ok && run(m_db, QStringLiteral("INSERT OR IGNORE INTO refs (object, conv, msg, own) SELECT ?, %1;")
                                 .arg(QLatin1String(select)), {object});
    }
    ok = ok && run(m_db, QStringLiteral("INSERT INTO clis SELECT ?, conv_id, id, cli_msg_id FROM content.messages "
                                        "WHERE cli_msg_id <> '';"), {object});
    if (tombstones) {
        const QString columns = QStringLiteral("INSERT OR IGNORE INTO applied SELECT r.object, t.conv_id, t.msg_id, t.kind ");
        ok = ok
            && run(m_db, columns + QStringLiteral("FROM seg.message_tombstones t JOIN main.refs r ON r.conv = t.conv_id "
                                                  "AND r.msg = t.msg_id WHERE r.object = ?;"), {object})
            && run(m_db, columns + kQuoteByCli + QStringLiteral(" WHERE r.object = ?;"), {object});
    }
    if (ok && m_db.commit()) return true;
    m_db.rollback();
    return false;
}

bool BackupIndex::stale(const QString& tombstonesPath, const QSet<QString>& excluded, qint64 now, QSet<QString>* objects) {
    const Attached tombstones(m_db, tombstonesPath, QStringLiteral("seg"));
    if (!tombstones || !run(m_db, QStringLiteral("DELETE FROM temp.excluded;"))) return false;
    for (const QString& id : excluded) {
        if (!run(m_db, QStringLiteral("INSERT INTO temp.excluded VALUES (?);"), {id})) return false;
    }
    const QString pending = QStringLiteral(
        " WHERE NOT EXISTS (SELECT 1 FROM main.applied a WHERE a.object = r.object AND a.conv = t.conv_id "
        "AND a.msg = t.msg_id AND a.kind = t.kind)");
    Db::Query q(m_db);
    q.prepare(QStringLiteral("SELECT r.object FROM seg.message_tombstones t JOIN main.refs r ON r.conv = t.conv_id "
                             "AND r.msg = t.msg_id")
              + pending + QStringLiteral(" UNION SELECT r.object ") + kQuoteByCli + pending
              + QStringLiteral(" UNION SELECT object FROM main.refs WHERE conv IN (SELECT id FROM temp.excluded) "
                               "UNION SELECT name FROM main.objects WHERE expire > 0 AND expire <= ?1;"));
    q.bindInt64(1, now);
    if (!q.exec()) return false;
    while (q.next()) objects->insert(q.textAt(0));
    return q.lastErrorText().isEmpty();
}

bool BackupIndex::writeQuoteStubs(const QString& tombstonesPath, const QString& basePath, const QString& stubsPath) {
    if (!assemble({}, {}, stubsPath).ok) return false;
    const Attached stubs(m_db, stubsPath, QStringLiteral("stubs"));
    const Attached tombstones(m_db, tombstonesPath, QStringLiteral("seg"));
    const Attached base(m_db, basePath, QStringLiteral("base"));
    return stubs && tombstones && base
        && run(m_db, QStringLiteral(
                   "INSERT OR IGNORE INTO stubs.messages (id, conv_id, cli_msg_id, text, is_recalled, sender_id, ts) "
                   "SELECT t.msg_id, t.conv_id, c.cli, t.text, 1, '', 0 FROM seg.message_tombstones t "
                   "JOIN main.clis c ON c.conv = t.conv_id AND c.msg = t.msg_id "
                   "WHERE EXISTS (SELECT 1 FROM base.messages m WHERE m.conv_id = t.conv_id AND m.quote_msg_id = c.cli) "
                   "AND NOT EXISTS (SELECT 1 FROM base.messages m WHERE m.id = t.msg_id);"));
}

QSet<QString> BackupIndex::objectsWith(const QString& convId) const {
    QSet<QString> objects;
    Db::Query q(m_db);
    q.prepare(QStringLiteral("SELECT DISTINCT object FROM refs WHERE conv = ?1;"));
    q.bindText(1, convId);
    if (!q.exec()) return objects;
    while (q.next()) objects.insert(q.textAt(0));
    return objects;
}

bool BackupIndex::covers(const QString& object, const QString& other) const {
    Db::Query q(m_db);
    q.prepare(QStringLiteral("SELECT 1 FROM refs o WHERE o.object = ?1 AND o.own = 1 AND NOT EXISTS (SELECT 1 FROM refs r "
                             "WHERE r.object = ?2 AND r.own = 1 AND r.conv = o.conv AND r.msg = o.msg) LIMIT 1;"));
    q.bindText(1, other);
    q.bindText(2, object);
    return q.exec() && !q.next() && q.lastErrorText().isEmpty();
}

bool BackupIndex::keepOnly(const QSet<QString>& objects) {
    QSet<QString> gone;
    {
        Db::Query q(m_db);
        if (!q.exec(QStringLiteral("SELECT name FROM objects;"))) return false;
        while (q.next()) {
            if (!objects.contains(q.textAt(0))) gone.insert(q.textAt(0));
        }
    }
    if (gone.isEmpty()) return true;
    if (!m_db.transaction()) return false;
    bool ok = true;
    for (const QString& object : std::as_const(gone)) {
        ok = ok && run(m_db, QStringLiteral("DELETE FROM objects WHERE name = ?;"), {object})
            && run(m_db, QStringLiteral("DELETE FROM refs WHERE object = ?;"), {object})
            && run(m_db, QStringLiteral("DELETE FROM clis WHERE object = ?;"), {object})
            && run(m_db, QStringLiteral("DELETE FROM applied WHERE object = ?;"), {object});
    }
    if (ok && m_db.commit()) return true;
    m_db.rollback();
    return false;
}

int BackupIndex::messageCount() const {
    Db::Query q(m_db);
    return q.exec(QStringLiteral("SELECT count(*) FROM (SELECT DISTINCT conv, msg FROM refs WHERE own = 1);")) && q.next()
               ? static_cast<int>(q.int64At(0))
               : 0;
}

qint64 BackupIndex::nextExpiry() const {
    Db::Query q(m_db);
    return q.exec(QStringLiteral("SELECT coalesce(min(expire), 0) FROM objects WHERE expire > 0;")) && q.next() ? q.int64At(0) : 0;
}

}
