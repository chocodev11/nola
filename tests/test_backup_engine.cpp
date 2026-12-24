#include "test_backup_support.h"

#include "core/backup/backup_engine.h"

#include "core/offline/media_archive.h"

#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStandardPaths>

using namespace BackupTest;
using Backup::BackupEngine;
using State = Backup::BackupEngine::State;

namespace {

const QString kSecretKey = QStringLiteral("khoa-bi-mat-thu-nghiem-123456");

QVariantMap config() {
    return {{"endpoint", "https://storage.example"}, {"bucket", "thu"}, {"accessKey", "AKIDTEST"}, {"secretKey", kSecretKey}};
}

QString prefixOf(const QString& uid) {
    return Offline::MediaArchive::accountHashOf(uid) + "/";
}

struct App {
    std::unique_ptr<QTemporaryDir> dir = std::make_unique<QTemporaryDir>();
    std::unique_ptr<ZaloOfflineStore> db;
    std::shared_ptr<Bucket> bucket;
    QSet<QString> hidden;
    bool hiddenLoaded{true};
    bool online{true};
    int refreshed{0};
    std::unique_ptr<BackupEngine> engine;
    std::unique_ptr<QSignalSpy> finished;
    std::unique_ptr<QSignalSpy> recovery;
    std::unique_ptr<QSignalSpy> restored;

    explicit App(std::shared_ptr<Bucket> shared) : bucket(std::move(shared)) {
        db = std::make_unique<ZaloOfflineStore>(dir->filePath("offline.db"));
        db->bindOwner(kOwner);
        start();
    }

    void start() {
        engine = std::make_unique<BackupEngine>();
        engine->setDirectoryForTesting(dir->filePath("backup"));
        engine->setPassphraseCostForTesting(kCheapCost);
        engine->setStoreFactoryForTesting([bucket = bucket](const Backup::S3Config& config, const QString& account, auto) {
            const QString prefix = config.prefix.isEmpty() ? QString() : config.prefix + "/";
            return std::make_unique<FakeStore>(bucket, prefix + account + "/");
        });
        engine->setHost({db.get(), [this] { return online; }, [this] { return hidden; }, [this] { return hiddenLoaded; },
                         [] { return QStringLiteral("en"); }, [this] { ++refreshed; }});
        finished = std::make_unique<QSignalSpy>(engine.get(), &BackupEngine::operationFinished);
        recovery = std::make_unique<QSignalSpy>(engine.get(), &BackupEngine::recoveryKeyReady);
        restored = std::make_unique<QSignalSpy>(engine.get(), &BackupEngine::restoreFinished);
    }

    void login(const QString& uid = kOwner) {
        db->bindOwner(uid);
        engine->sessionChanged(true, uid);
        QTRY_VERIFY(!engine->busy());
    }

    bool wait(const QString& operation) {
        for (QElapsedTimer clock; clock.elapsed() < timeout; QTest::qWait(5)) {
            for (int i = 0; i < finished->size(); ++i) {
                const QList<QVariant> args = finished->at(i);
                if (args.at(0).toString() != operation) continue;
                const bool ok = args.at(1).toBool();
                if (!ok) lastMessage = args.at(2).toString();
                finished->removeAt(i);
                return ok;
            }
        }
        lastMessage = "timed out";
        return false;
    }

    QString lastMessage;
    int timeout{20000};

    bool setUp() {
        login();
        engine->setupStore(config());
        if (!wait("setup")) return false;
        engine->createPassphrase(kPassphrase);
        return wait("passphrase");
    }

    bool join() {
        login();
        engine->setupStore(config());
        if (!wait("setup")) return false;
        engine->unlock(kPassphrase);
        return wait("unlock");
    }

    bool backUp() {
        engine->backUpNow();
        return wait("backup");
    }

    bool restore() {
        engine->restore();
        for (QElapsedTimer clock; restored->isEmpty() && clock.elapsed() < timeout;) QTest::qWait(5);
        return !restored->isEmpty() && restored->takeFirst().at(0).toBool();
    }

    void fill(const QString& prefix = {}) {
        for (int i = 0; i < 12; ++i) save(*db, message(prefix + QString::number(100 + i), at(2026, 1 + i % 3, 1 + i), "tin"));
    }

    int manifests(const QString& uid = kOwner) const {
        QMutexLocker lock(&bucket->mutex);
        int count = 0;
        for (const QString& name : bucket->objects.keys())
            count += name.startsWith(prefixOf(uid) + "d/") && name.endsWith("/manifest");
        return count;
    }

    int uploads() const {
        QMutexLocker lock(&bucket->mutex);
        return int(bucket->log.filter(QRegularExpression("^put ")).size());
    }
};

struct Heartbeat {
    QTimer timer;
    QElapsedTimer gap;
    qint64 longest{0};

    Heartbeat() {
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] { longest = qMax(longest, gap.restart()); });
        gap.start();
        timer.start(1);
    }

    qint64 take() {
        QTest::qWait(20);
        return std::exchange(longest, 0);
    }
};

std::shared_ptr<Bucket> accountBucket(const std::shared_ptr<Bucket>& bucket) {
    auto out = std::make_shared<Bucket>();
    QMutexLocker lock(&bucket->mutex);
    for (auto it = bucket->objects.cbegin(); it != bucket->objects.cend(); ++it) {
        if (it.key().startsWith(prefixOf(kOwner))) out->objects.insert(it.key().mid(prefixOf(kOwner).size()), it.value());
    }
    return out;
}

bool anyFileContains(const QString& root, const QByteArray& needle) {
    QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly) && file.readAll().contains(needle)) return true;
    }
    return false;
}

}

class TestBackupEngine : public QObject {
    Q_OBJECT

private:
    std::shared_ptr<Bucket> m_bucket;

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
    }

    void init() { m_bucket = std::make_shared<Bucket>(); }

    void setUpBackUpAndRestoreElsewhere() {
        App first(m_bucket);
        QCOMPARE(first.engine->state(), State::Detached);
        first.login();
        QCOMPARE(first.engine->state(), State::NotConfigured);
        first.engine->setupStore(config());
        QVERIFY2(first.wait("setup"), qPrintable(first.lastMessage));
        QCOMPARE(first.engine->state(), State::NeedsPassphrase);
        QVERIFY(first.db->backupTrackingEnabled());
        first.fill();
        first.engine->createPassphrase(kPassphrase);
        QVERIFY2(first.wait("passphrase"), qPrintable(first.lastMessage));
        QCOMPARE(first.engine->state(), State::Ready);
        QCOMPARE(first.recovery->size(), 1);
        const QString recovery = first.recovery->first().first().toString();
        QVERIFY(!recovery.isEmpty());
        QVERIFY(!first.engine->keyringAvailable());
        QVERIFY2(first.backUp(), qPrintable(first.lastMessage));
        QCOMPARE(first.engine->messageCount(), 12);
        QVERIFY(first.engine->lastSuccessTime() > 0);
        QVERIFY(first.engine->lastError().isEmpty());
        for (const QString& secret : {kSecretKey, kPassphrase, recovery})
            QVERIFY(!anyFileContains(first.dir->path(), secret.toUtf8()));
        QVERIFY(QDir(first.dir->filePath("backup/tmp")).isEmpty());

        const QByteArray key = m_bucket->objects.value(prefixOf(kOwner) + "key");
        App second(m_bucket);
        second.login();
        second.engine->setupStore(config());
        QVERIFY(second.wait("setup"));
        QCOMPARE(second.engine->state(), State::Locked);
        second.engine->createPassphrase("khac");
        QVERIFY(!second.wait("passphrase"));
        second.engine->unlock("sai");
        QVERIFY(!second.wait("unlock"));
        QCOMPARE(second.lastMessage, "Wrong passphrase or recovery key.");
        QCOMPARE(second.engine->state(), State::Locked);
        QCOMPARE(m_bucket->objects.value(prefixOf(kOwner) + "key"), key);
        second.engine->useRecoveryKey(recovery);
        QVERIFY2(second.wait("recovery"), qPrintable(second.lastMessage));
        second.engine->setSliceRowsForTesting(5);
        QVERIFY(second.restore());
        QCOMPARE(ids(second.db->databasePath()), ids(first.db->databasePath()));
        QCOMPARE(second.refreshed, 1);
        QCOMPARE(second.engine->state(), State::Ready);

        second.engine->changePassphrase("cum moi");
        QVERIFY2(second.wait("change"), qPrintable(second.lastMessage));
        first.engine->unlock("cum moi");
        QVERIFY2(first.wait("unlock"), qPrintable(first.lastMessage));
    }

    void withoutAKeyringNothingUnlocksByItself() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.engine.reset();
        app.start();
        app.login();
        QCOMPARE(app.engine->state(), State::NeedsCredentials);
        QCOMPARE(app.engine->bucket(), "thu");
        app.engine->backUpNow();
        QVERIFY(!app.wait("backup"));
        QVERIFY(app.join());
        QCOMPARE(app.engine->state(), State::Ready);
    }

    void noUploadBeforeTheHiddenListOrWhileOffline() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        const int uploads = app.uploads();
        app.hiddenLoaded = false;
        QCOMPARE(app.engine->state(), State::WaitingForChats);
        app.engine->backUpNow();
        QVERIFY(!app.wait("backup"));
        app.engine->restore();
        QCOMPARE(app.restored->size(), 1);
        for (int i = 0; i < 2; ++i) {
            app.engine->advanceClockForTesting(3600000);
            app.engine->refresh();
            QTest::qWait(100);
        }
        app.hiddenLoaded = true;
        app.online = false;
        QCOMPARE(app.engine->state(), State::Offline);
        app.engine->advanceClockForTesting(3600000);
        app.engine->refresh();
        QTest::qWait(200);
        QCOMPARE(app.uploads(), uploads);
    }

    void changesAreBackedUpOnSchedule() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        app.engine->refresh();
        QTest::qWait(300);
        QCOMPARE(app.manifests(), 0);
        app.engine->advanceClockForTesting(Backup::Schedule::kQuietMs + 1000);
        app.engine->refresh();
        QVERIFY2(app.wait("backup"), qPrintable(app.lastMessage));
        QCOMPARE(app.manifests(), 1);

        QVERIFY(app.db->recordRecall("2", "100", "undo", "2", "Tin nhắn đã thu hồi", at(2026, 3, 1)));
        app.engine->refresh();
        QTest::qWait(300);
        QCOMPARE(app.finished->size(), 0);
        app.engine->advanceClockForTesting(Backup::Schedule::kUrgentMs + 1000);
        app.engine->refresh();
        QVERIFY2(app.wait("backup"), qPrintable(app.lastMessage));
    }

    void clearingTheCacheAbortsTheRun() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QSemaphore reached;
        QSemaphore resume;
        std::atomic<bool> held{false};
        m_bucket->hook = [&](const QString& call) {
            if (!call.startsWith("put ") || held.exchange(true)) return;
            reached.release();
            resume.tryAcquire(1, 10000);
        };
        app.engine->backUpNow();
        QVERIFY(reached.tryAcquire(1, 10000));
        QVERIFY(app.db->clearCache());
        QCOMPARE(app.engine->state(), State::Detached);
        resume.release();
        app.engine->sessionChanged(true, kOwner);
        QCOMPARE(app.engine->state(), State::Detached);
        app.engine.reset();
        QCOMPARE(app.manifests(), 0);
        m_bucket->hook = {};

        app.start();
        app.engine->sessionChanged(false, {});
        QVERIFY(app.join());
        QVERIFY(app.db->backupTrackingEnabled());
    }

    void hidingAChatDuringARunKeepsItOut() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        save(*app.db, message("900", at(2026, 1, 9), "rieng"), "55");
        QSemaphore reached;
        QSemaphore resume;
        std::atomic<bool> held{false};
        m_bucket->hook = [&](const QString& call) {
            if (!call.startsWith("put ") || held.exchange(true)) return;
            reached.release();
            resume.tryAcquire(1, 10000);
        };
        app.engine->backUpNow();
        QVERIFY(reached.tryAcquire(1, 10000));
        app.hidden = {"55"};
        app.engine->hiddenChanged();
        resume.release();
        QVERIFY(!app.wait("backup"));
        QCOMPARE(app.manifests(), 0);
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        QCOMPARE(app.engine->messageCount(), 12);
    }

    void theLossStopAsksThenContinues() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QVERIFY(app.backUp());
        {
            Db::Database db = Db::Database::open(app.db->databasePath(), Db::OpenMode::ReadWrite);
            Db::Query q(db);
            QVERIFY(q.exec(u"DELETE FROM messages WHERE id IN ('100','103','106');"));
            QVERIFY(q.exec(u"UPDATE backup_dirty SET removed = 0;"));
        }
        const int uploads = app.uploads();
        QVERIFY(app.backUp());
        QCOMPARE(app.engine->state(), State::NeedsConfirmation);
        QCOMPARE(app.engine->suspiciousMonths().size(), 1);
        QCOMPARE(app.engine->suspiciousMonths().first().toMap().value("after").toInt(), 1);
        QCOMPARE(app.uploads(), uploads);
        app.engine->advanceClockForTesting(3600000);
        app.engine->refresh();
        QTest::qWait(200);
        QCOMPARE(app.uploads(), uploads);
        app.engine->continueBackup();
        QVERIFY2(app.wait("backup"), qPrintable(app.lastMessage));
        QCOMPARE(app.engine->state(), State::Ready);
        QCOMPARE(app.engine->messageCount(), 9);
    }

    void deletedChatsAreAskedAbout() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        save(*app.db, message("900", at(2026, 1, 9), "rieng"), "55");
        QVERIFY(app.backUp());
        QVERIFY(ZaloOfflineStore::deleteConversationAt(app.db->databasePath(), "55"));
        app.engine->refresh();
        QTRY_COMPARE(app.engine->waitingDeletedChats(), 1);
        app.engine->answerDeletedChats(true);
        QVERIFY2(app.wait("chats"), qPrintable(app.lastMessage));
        QVERIFY2(app.wait("backup"), qPrintable(app.lastMessage));
        QCOMPARE(app.engine->waitingDeletedChats(), 0);
        QCOMPARE(app.engine->messageCount(), 12);
    }

    void accountsStayApart() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QVERIFY(app.backUp());
        const auto first = m_bucket->objects;

        app.db->bindOwner("901");
        QCOMPARE(app.engine->state(), State::Detached);
        app.login("901");
        QCOMPARE(app.engine->state(), State::NotConfigured);
        app.engine->setupStore(config());
        QVERIFY(app.wait("setup"));
        QCOMPARE(app.engine->state(), State::NeedsPassphrase);
        app.engine->createPassphrase(kPassphrase);
        QVERIFY(app.wait("passphrase"));
        app.fill("9");
        QVERIFY(app.backUp());
        QCOMPARE(app.manifests("901"), 1);
        for (auto it = first.cbegin(); it != first.cend(); ++it) QCOMPARE(m_bucket->objects.value(it.key()), it.value());

        app.engine->sessionChanged(false, {});
        QVERIFY(app.db->clearCache());
        QVERIFY(app.join());
        QVERIFY(app.restore());
        QCOMPARE(ids(app.db->databasePath()).size(), 12);
        QVERIFY(!ids(app.db->databasePath()).contains("9100"));
    }

    void disconnectKeepsAndDeleteNeedsConfirmation() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QVERIFY(app.backUp());
        const auto objects = m_bucket->objects;
        app.engine->disconnectStore();
        QVERIFY2(app.wait("disconnect"), qPrintable(app.lastMessage));
        QCOMPARE(app.engine->state(), State::NotConfigured);
        QVERIFY(!app.db->backupTrackingEnabled());
        QCOMPARE(m_bucket->objects, objects);

        QVERIFY(app.join());
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        QCOMPARE(app.manifests(), 1);
        app.engine->deleteRemoteBackup(false);
        QVERIFY(!app.wait("delete"));
        QCOMPARE(app.manifests(), 1);
        app.engine->deleteRemoteBackup(true);
        QVERIFY2(app.wait("delete"), qPrintable(app.lastMessage));
        QCOMPARE(app.manifests(), 0);
        QVERIFY(m_bucket->objects.contains(prefixOf(kOwner) + "key"));
        QCOMPARE(app.engine->state(), State::NotConfigured);
    }
    void aRecallIsNotLostAtLogout_data() {
        QTest::addColumn<bool>("inBase");
        QTest::addColumn<bool>("failedRun");
        QTest::newRow("current month") << false << false;
        QTest::newRow("current month, one failed run") << false << true;
        QTest::newRow("base") << true << false;
        QTest::newRow("base, one failed run") << true << true;
    }

    void aRecallIsNotLostAtLogout() {
        QFETCH(bool, inBase);
        QFETCH(bool, failedRun);
        const QString secret = QStringLiteral("noi dung se thu hoi 5521");
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QVERIFY(save(*app.db, message("555", at(2026, 2, 9), secret)));
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        const auto logOut = [&app] {
            QVERIFY(app.db->clearCache());
            app.engine->sessionChanged(false, {});
        };
        if (inBase) {
            logOut();
            QVERIFY2(app.join(), qPrintable(app.lastMessage));
            QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        }

        QVERIFY(app.db->recordRecall("2", "555", "undo", "2", "Tin nhắn đã thu hồi", at(2026, 3, 1)));
        logOut();
        const QString file = app.dir->filePath("backup/" + Offline::MediaArchive::accountHashOf(kOwner) + "/tombstones.json");
        QVERIFY(QFile::exists(file));
        QCOMPARE(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        QVERIFY(!anyFileContains(app.dir->filePath("backup"), secret.toUtf8()));
        app.engine.reset();
        app.start();
        QVERIFY2(app.join(), qPrintable(app.lastMessage));
        if (failedRun) {
            m_bucket->down = true;
            QVERIFY(!app.backUp());
            m_bucket->down = false;
            QVERIFY(QFile::exists(file));
        }
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        QVERIFY(!QFile::exists(file));

        const auto stored = accountBucket(m_bucket);
        FakeStore store(stored);
        Backup::SecretKey master;
        QTemporaryDir temp;
        QVERIFY(Backup::unlockKey(store, temp.path(), kPassphrase, &master).ok());
        QCOMPARE(leaks(stored, master, secret), QStringList());
        QVERIFY(app.restore());
        QVERIFY(texts(app.db->databasePath()).contains("555=Tin nhắn đã thu hồi"));
    }

    void aLostKeyObjectIsWrittenAgain() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        QVERIFY(app.backUp());
        m_bucket->objects.remove(prefixOf(kOwner) + "key");
        save(*app.db, message("700", at(2026, 1, 20), "sau khi mat khoa"));
        QVERIFY(!app.backUp());
        QCOMPARE(app.engine->state(), State::NeedsPassphrase);
        app.engine->createPassphrase("cum moi");
        QVERIFY2(app.wait("passphrase"), qPrintable(app.lastMessage));
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));

        App other(m_bucket);
        other.login();
        other.engine->setupStore(config());
        QVERIFY(other.wait("setup"));
        other.engine->unlock("cum moi");
        QVERIFY2(other.wait("unlock"), qPrintable(other.lastMessage));
        QCOMPARE(other.engine->machineCount(), 0);
        QVERIFY(other.restore());
        QCOMPARE(other.engine->machineCount(), 1);
        QCOMPARE(ids(other.db->databasePath()).size(), 13);
    }

    void withoutTheMasterKeyAnotherFolderIsTheWayOn() {
        App first(m_bucket);
        QVERIFY(first.setUp());
        first.fill();
        QVERIFY(first.backUp());
        m_bucket->objects.remove(prefixOf(kOwner) + "key");
        const auto before = m_bucket->objects;

        App app(m_bucket);
        app.login();
        app.engine->setupStore(config());
        QVERIFY(app.wait("setup"));
        QCOMPARE(app.engine->state(), State::NeedsPassphrase);
        app.engine->createPassphrase(kPassphrase);
        QVERIFY(!app.wait("passphrase"));
        QCOMPARE(app.lastMessage, "The backup there cannot be opened any more. Choose another folder.");
        QCOMPARE(app.recovery->size(), 0);
        QCOMPARE(m_bucket->objects, before);

        QVariantMap elsewhere = config();
        elsewhere.insert("prefix", "khac");
        app.engine->setupStore(elsewhere);
        QVERIFY2(app.wait("setup"), qPrintable(app.lastMessage));
        app.engine->createPassphrase(kPassphrase);
        QVERIFY2(app.wait("passphrase"), qPrintable(app.lastMessage));
        app.fill();
        QVERIFY2(app.backUp(), qPrintable(app.lastMessage));
        for (auto it = before.cbegin(); it != before.cend(); ++it) QCOMPARE(m_bucket->objects.value(it.key()), it.value());
    }

    void pendingChangesAndStorageErrors() {
        App app(m_bucket);
        QVERIFY(app.setUp());
        app.fill();
        app.engine->refresh();
        QTRY_VERIFY(app.engine->pendingChanges());
        QVERIFY(app.backUp());
        QVERIFY(!app.engine->pendingChanges());

        m_bucket->failure = StoreError::Other;
        m_bucket->failureCode = "InternalError";
        m_bucket->down = true;
        app.engine->testConnection(config());
        QVERIFY(!app.wait("test"));
        QCOMPARE(app.lastMessage, "The storage reported an error.");
        QCOMPARE(app.engine->lastError(), app.lastMessage);
        QVERIFY(!app.backUp());
        QCOMPARE(app.lastMessage, "The storage reported an error. It will be retried.");
        QCOMPARE(app.engine->lastError(), app.lastMessage);
    }

    void longestMainThreadStall() {
        const int total = qEnvironmentVariableIntValue("ZALOS_BACKUP_MEASURE");
        if (total <= 0) QSKIP("set ZALOS_BACKUP_MEASURE to a message count, for example 500000");

        App first(m_bucket);
        first.timeout = 600000;
        {
            Db::Database db = Db::Database::open(first.db->databasePath(), Db::OpenMode::ReadWrite);
            Db::Query q(db);
            QVERIFY(q.prepare(QStringLiteral(
                "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < ?1) "
                "INSERT INTO messages (id, conv_id, sender_id, sender_name, text, ts, cli_msg_id, message_type, is_mine, status) "
                "SELECT CAST(1000000 + i AS TEXT), CAST(i % 200 AS TEXT), '2', 'Người 2', "
                "'tin nhắn thử nghiệm số ' || i || ' ' || lower(hex(randomblob(24))), "
                "?2 + i * (63072000000 / ?1), 'c' || i, 'text', i % 2, 'sent' FROM n;")));
            q.bindInt64(1, total);
            q.bindInt64(2, at(2024, 1, 1));
            QVERIFY2(q.exec(), qPrintable(q.lastErrorText()));
        }
        first.login();
        Heartbeat heartbeat;
        QElapsedTimer clock;
        const auto measure = [&](const char* step) {
            const qint64 took = clock.restart();
            qInfo("%s: longest main-thread stall %lld ms, took %lld ms", step, heartbeat.take(), took);
            clock.restart();
        };
        clock.start();
        first.engine->setupStore(config());
        QVERIFY2(first.wait("setup"), qPrintable(first.lastMessage));
        measure("setup (first tracking)");
        first.engine->createPassphrase(kPassphrase);
        QVERIFY2(first.wait("passphrase"), qPrintable(first.lastMessage));
        measure("passphrase");
        QVERIFY2(first.backUp(), qPrintable(first.lastMessage));
        measure("first backup");
        QCOMPARE(first.engine->messageCount(), total);
        save(*first.db, message("2000000", at(2025, 12, 30), "tin moi"));
        heartbeat.take();
        clock.restart();
        QVERIFY2(first.backUp(), qPrintable(first.lastMessage));
        measure("second backup");

        App second(m_bucket);
        second.timeout = 600000;
        QVERIFY(second.join());
        heartbeat.take();
        clock.restart();
        QVERIFY(second.restore());
        measure("restore into an empty database");
        qInfo("longest single merge call: %lld ms", second.engine->longestMergeMsForTesting());
        QVERIFY(second.restore());
        measure("restore again over the same messages");
        qInfo("longest single merge call: %lld ms", second.engine->longestMergeMsForTesting());
        QCOMPARE(query(second.db->databasePath(), QStringLiteral("SELECT count(*) FROM messages;")),
                 QStringList{QString::number(total + 1)});
    }

};

QTEST_GUILESS_MAIN(TestBackupEngine)
#include "test_backup_engine.moc"
