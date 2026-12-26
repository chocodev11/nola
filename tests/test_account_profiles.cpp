#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "app_identity.h"
#include "core/platform/account_profiles.h"
#include "core/platform/single_instance.h"

using Zalos::Core::Platform::AccountProfiles;
using Zalos::Core::Platform::SingleInstance;

class TestAccountProfiles : public QObject {
    Q_OBJECT

private slots:
    void init() {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        Zalos::Core::applyAppIdentity();
        QSettings().clear();
        for (int id = 2; id <= AccountProfiles::kMaxAccounts + 1; ++id) settingsOf(QString::number(id)).clear();
    }

    void argumentNamesTheProfile_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("id");
        QTest::newRow("none") << QStringList{"nola"} << QString();
        QTest::newRow("two words") << QStringList{"nola", "--hidden", "--profile", "3"} << "3";
        QTest::newRow("one word") << QStringList{"nola", "--profile=12"} << "12";
        QTest::newRow("path") << QStringList{"nola", "--profile", "../x"} << QString();
        QTest::newRow("missing") << QStringList{"nola", "--profile"} << QString();
    }

    void argumentNamesTheProfile() {
        QFETCH(QStringList, arguments);
        QFETCH(QString, id);
        QList<QByteArray> bytes;
        QList<char*> argv;
        for (const QString& argument : std::as_const(arguments)) bytes << argument.toUtf8();
        for (QByteArray& argument : bytes) argv << argument.data();
        QCOMPARE(AccountProfiles::fromArguments(int(argv.size()), argv.data()), id);
    }

    void profileHasItsOwnPlace() {
        QCOMPARE(Zalos::Core::profileId(), QString());
        const QString settings = QSettings().fileName();
        const QString instance = SingleInstance::defaultId();
        Zalos::Core::applyAppIdentity(QStringLiteral("2"));
        QCOMPARE(Zalos::Core::profileId(), QStringLiteral("2"));
        QVERIFY(QSettings().fileName() != settings);
        QVERIFY(SingleInstance::defaultId() != instance);
        QCOMPARE(QFileInfo(SingleInstance::defaultId()).path(), QFileInfo(instance).path());
    }

    void windowsSeeEachOther() {
        AccountProfiles first(m_dir->path(), QString());
        AccountProfiles second(m_dir->path(), QStringLiteral("2"));
        QSignalSpy changed(&first, &AccountProfiles::changed);
        first.signedIn(QStringLiteral("100"), QStringLiteral("An"), {});
        second.signedIn(QStringLiteral("200"), QStringLiteral("Bình"), QStringLiteral("a.jpg"));
        second.setUnread(4);
        QTRY_COMPARE(first.unreadElsewhere(), 4);
        QVERIFY(!changed.isEmpty());
        QCOMPARE(first.others().size(), 1);
        QCOMPARE(first.others().at(0).toMap().value(QStringLiteral("profile")).toString(), QStringLiteral("2"));
        QCOMPARE(first.others().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Bình"));
        QTRY_VERIFY(second.several());
        second.signedOut();
        QTRY_VERIFY(!first.several());
        QCOMPARE(first.unreadElsewhere(), 0);
    }

    void sameAccountTwiceIsReported() {
        AccountProfiles first(m_dir->path(), QString());
        first.signedIn(QStringLiteral("100"), QStringLiteral("An"), {});
        AccountProfiles second(m_dir->path(), QStringLiteral("2"));
        QSignalSpy twice(&second, &AccountProfiles::alreadySignedIn);
        second.signedIn(QStringLiteral("100"), QStringLiteral("An"), {});
        QCOMPARE(twice.size(), 1);
        second.signedIn(QStringLiteral("100"), QStringLiteral("An B"), {});
        QCOMPARE(twice.size(), 1);
    }

    void addTakesAFreePlaceAndKeepsTheLook() {
        QSettings().setValue(QStringLiteral("appearance/themeMode"), QStringLiteral("dark"));
        QSettings().setValue(QStringLiteral("settings/language"), QStringLiteral("vi"));
        QSettings().setValue(QStringLiteral("auth/uid"), QStringLiteral("100"));
        QSettings().setValue(QStringLiteral("lock/hash"), QStringLiteral("secret"));
        AccountProfiles first(m_dir->path(), QString());
        QList<QStringList> started;
        first.setLauncher([&started](const QStringList& arguments) {
            started << arguments;
            return true;
        });
        first.signedIn(QStringLiteral("100"), QStringLiteral("An"), {});
        first.add();
        QCOMPARE(started, (QList<QStringList>{{"--profile", "2"}}));
        QCOMPARE(settingsOf(QStringLiteral("2")).value(QStringLiteral("appearance/themeMode")).toString(), QStringLiteral("dark"));
        QCOMPARE(settingsOf(QStringLiteral("2")).value(QStringLiteral("settings/language")).toString(), QStringLiteral("vi"));
        QVERIFY(!settingsOf(QStringLiteral("2")).contains(QStringLiteral("auth/uid")));
        QVERIFY(!settingsOf(QStringLiteral("2")).contains(QStringLiteral("lock/hash")));

        AccountProfiles second(m_dir->path(), QStringLiteral("2"));
        second.signedIn(QStringLiteral("200"), QStringLiteral("Bình"), {});
        QTRY_VERIFY(first.several());
        first.add();
        QCOMPARE(started.last(), (QStringList{"--profile", "3"}));
        first.open(QStringLiteral("2"));
        QCOMPARE(started.last(), (QStringList{"--profile", "2"}));
        second.setLauncher([&started](const QStringList& arguments) {
            started << arguments;
            return true;
        });
        second.open(QString());
        QCOMPARE(started.last(), QStringList());
        second.signedOut();
        QTRY_VERIFY(!first.several());
        first.add();
        QCOMPARE(started.last(), (QStringList{"--profile", "2"}));
    }

    void openedAccountsStartAgain() {
        {
            AccountProfiles second(m_dir->path(), QStringLiteral("2"));
            second.signedIn(QStringLiteral("200"), QStringLiteral("Bình"), {});
            AccountProfiles third(m_dir->path(), QStringLiteral("3"));
            third.signedIn(QStringLiteral("300"), QStringLiteral("Chi"), {});
            third.setOpen(false);
        }
        AccountProfiles first(m_dir->path(), QString());
        QVERIFY(first.anotherOpen());
        QVERIFY(!first.ownSignedIn());
        QList<QStringList> started;
        first.setLauncher([&started](const QStringList& arguments) {
            started << arguments;
            return true;
        });
        first.startOpened(true);
        QCOMPARE(started, (QList<QStringList>{{"--profile", "2", "--hidden"}}));
    }

    void brokenListIsIgnored() {
        QFile file(m_dir->path() + QStringLiteral("/accounts.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"accounts\":[{\"id\":\"../../x\",\"uid\":\"1\"},7");
        file.close();
        AccountProfiles first(m_dir->path(), QString());
        QVERIFY(!first.several());
        first.signedIn(QStringLiteral("100"), QStringLiteral("An"), {});
        QVERIFY(AccountProfiles(m_dir->path(), QStringLiteral("2")).several());
    }

    void otherWindowsAreAskedToQuit() {
        const QString id = QStringLiteral("nola-test-quit");
        SingleInstance running(id, m_dir->path());
        QVERIFY(running.start());
        QSignalSpy quit(&running, &SingleInstance::quitRequested);
        const SingleInstance other(id, m_dir->path());
        other.askToQuit();
        QTRY_COMPARE(quit.size(), 1);
        QVERIFY(!other.waitUntilClosed(50));
        running.release();
        QVERIFY(other.waitUntilClosed(1000));
    }

private:
    static QSettings settingsOf(const QString& id) {
        return QSettings(QSettings::defaultFormat(), QSettings::UserScope, QCoreApplication::organizationName(),
                         Zalos::Core::profileName(id));
    }

    std::unique_ptr<QTemporaryDir> m_dir;
};

QTEST_GUILESS_MAIN(TestAccountProfiles)
#include "test_account_profiles.moc"
