#pragma once

#include <QtQml/qqmlregistration.h>

#include <QFileSystemWatcher>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>

namespace Zalos::Core::Platform {

struct AccountEntry {
    QString id;
    QString uid;
    QString name;
    QString avatar;
    int unread{0};
    bool open{false};

    bool operator==(const AccountEntry&) const = default;
};

class AccountProfiles : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantList others READ others NOTIFY changed FINAL)
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)
    Q_PROPERTY(int unreadElsewhere READ unreadElsewhere NOTIFY changed FINAL)
    Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed FINAL)
    Q_PROPERTY(bool secondary READ secondary CONSTANT FINAL)

public:
    static constexpr int kMaxAccounts = 8;

    static inline AccountProfiles* s_instance = nullptr;

    explicit AccountProfiles(QObject* parent = nullptr);
    AccountProfiles(const QString& directory, const QString& ownId, QObject* parent = nullptr);
    ~AccountProfiles() override;

    static QString fromArguments(int argc, char* argv[]);

    void setLauncher(std::function<bool(const QStringList& arguments)> launcher) { m_launcher = std::move(launcher); }

    QVariantList others() const;
    bool several() const;
    int unreadElsewhere() const;
    bool canAdd() const;
    bool secondary() const { return !m_ownId.isEmpty(); }
    bool ownSignedIn() const;
    bool anotherOpen() const;

    Q_INVOKABLE void open(const QString& id);
    Q_INVOKABLE void add();

    void signedIn(const QString& uid, const QString& name, const QString& avatar);
    void signedOut();
    void setUnread(int unread);
    void setOpen(bool open);
    void startOpened(bool hidden);
    void quitOthers();
    bool waitUntilOthersClosed(int timeoutMs) const;

signals:
    void changed();
    void alreadySignedIn(const QString& name);

private:
    const AccountEntry* find(const QString& id) const;
    QString instanceId(const QString& id) const;
    bool launch(const QString& id, const QStringList& more);
    void copyPreferences(const QString& id) const;
    void reload();
    void save();

    QString m_directory;
    QString m_file;
    QString m_ownId;
    AccountEntry m_own;
    bool m_dirty{false};
    QList<AccountEntry> m_entries;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    QTimer m_save;
    std::function<bool(const QStringList&)> m_launcher;
};

}
