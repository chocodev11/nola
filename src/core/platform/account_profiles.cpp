#include "account_profiles.h"

#include "app_identity.h"
#include "single_instance.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <string_view>

namespace Zalos::Core::Platform {

namespace {

constexpr int kReloadDelayMs = 80;
constexpr int kSaveDelayMs = 400;
constexpr int kLockTimeoutMs = 2000;
constexpr qint64 kMaxFileBytes = 1 << 20;

QString dataRoot() {
    return QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).path();
}

bool validId(const QString& id) {
    static const QRegularExpression pattern(QStringLiteral("^[1-9][0-9]?$"));
    return pattern.match(id).hasMatch();
}

QStringList profileIds() {
    QStringList ids{QString()};
    for (int number = 2; number <= AccountProfiles::kMaxAccounts + 1; ++number) ids << QString::number(number);
    return ids;
}

QList<AccountEntry> readEntries(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QJsonArray rows = QJsonDocument::fromJson(file.read(kMaxFileBytes)).object().value(QStringLiteral("accounts")).toArray();
    QList<AccountEntry> entries;
    for (const QJsonValue& value : rows) {
        const QJsonObject row = value.toObject();
        const QString id = row.value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && !validId(id)) continue;
        entries.append({id, row.value(QStringLiteral("uid")).toString(), row.value(QStringLiteral("name")).toString(),
                        row.value(QStringLiteral("avatar")).toString(), row.value(QStringLiteral("unread")).toInt(),
                        row.value(QStringLiteral("open")).toBool()});
    }
    return entries;
}

bool writeEntries(const QString& path, const QList<AccountEntry>& entries) {
    QJsonArray rows;
    for (const AccountEntry& entry : entries) {
        rows.append(QJsonObject{{QStringLiteral("id"), entry.id},
                                {QStringLiteral("uid"), entry.uid},
                                {QStringLiteral("name"), entry.name},
                                {QStringLiteral("avatar"), entry.avatar},
                                {QStringLiteral("unread"), entry.unread},
                                {QStringLiteral("open"), entry.open}});
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("accounts"), rows}}).toJson(QJsonDocument::Compact));
    return file.commit();
}

}

QString AccountProfiles::fromArguments(int argc, char* argv[]) {
    constexpr std::string_view option = "--profile";
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        QString id;
        if (argument == option && i + 1 < argc) id = QString::fromLatin1(argv[i + 1]);
        else if (argument.starts_with(option) && argument.substr(option.size()).starts_with('='))
            id = QString::fromLatin1(argv[i] + option.size() + 1);
        if (validId(id)) return id;
    }
    return {};
}

AccountProfiles::AccountProfiles(QObject* parent)
    : AccountProfiles(dataRoot() + QStringLiteral("/accounts"), profileId(), parent) {}

AccountProfiles::AccountProfiles(const QString& directory, const QString& ownId, QObject* parent)
    : QObject(parent), m_directory(directory), m_file(directory + QStringLiteral("/accounts.json")), m_ownId(ownId) {
    s_instance = this;
    m_own.id = ownId;
    QDir().mkpath(m_directory);
    m_entries = readEntries(m_file);
    if (const AccountEntry* own = find(m_ownId)) m_own = *own;
    m_watcher.addPath(m_directory);
    m_reload.setSingleShot(true);
    m_reload.setInterval(kReloadDelayMs);
    m_save.setSingleShot(true);
    m_save.setInterval(kSaveDelayMs);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));
    connect(&m_reload, &QTimer::timeout, this, &AccountProfiles::reload);
    connect(&m_save, &QTimer::timeout, this, &AccountProfiles::save);
}

AccountProfiles::~AccountProfiles() {
    if (m_dirty) save();
    if (s_instance == this) s_instance = nullptr;
}

const AccountEntry* AccountProfiles::find(const QString& id) const {
    const auto it = std::ranges::find(m_entries, id, &AccountEntry::id);
    return it == m_entries.cend() ? nullptr : &*it;
}

QVariantList AccountProfiles::others() const {
    QVariantList rows;
    for (const AccountEntry& entry : m_entries) {
        if (entry.id == m_ownId || entry.uid.isEmpty()) continue;
        rows.append(QVariantMap{{QStringLiteral("profile"), entry.id},
                                {QStringLiteral("name"), entry.name},
                                {QStringLiteral("avatar"), entry.avatar},
                                {QStringLiteral("unread"), entry.open ? entry.unread : 0},
                                {QStringLiteral("running"), entry.open}});
    }
    return rows;
}

bool AccountProfiles::several() const {
    return std::ranges::any_of(m_entries, [this](const AccountEntry& entry) {
        return entry.id != m_ownId && !entry.uid.isEmpty();
    });
}

int AccountProfiles::unreadElsewhere() const {
    int total = 0;
    for (const AccountEntry& entry : m_entries) {
        if (entry.id != m_ownId && !entry.uid.isEmpty() && entry.open) total += entry.unread;
    }
    return total;
}

bool AccountProfiles::canAdd() const {
    return std::ranges::count_if(m_entries, [](const AccountEntry& entry) { return !entry.uid.isEmpty(); }) < kMaxAccounts;
}

bool AccountProfiles::ownSignedIn() const { return !m_own.uid.isEmpty(); }

bool AccountProfiles::anotherOpen() const {
    return std::ranges::any_of(m_entries, [this](const AccountEntry& entry) {
        return entry.id != m_ownId && !entry.uid.isEmpty() && entry.open;
    });
}

void AccountProfiles::open(const QString& id) {
    if (id != m_ownId && find(id)) launch(id, {});
}

void AccountProfiles::add() {
    if (!canAdd()) return;
    for (const QString& id : profileIds()) {
        const AccountEntry* entry = find(id);
        if (id.isEmpty() || id == m_ownId || (entry && !entry->uid.isEmpty())) continue;
        copyPreferences(id);
        launch(id, {});
        return;
    }
}

bool AccountProfiles::launch(const QString& id, const QStringList& more) {
    QStringList arguments;
    if (!id.isEmpty()) arguments << QStringLiteral("--profile") << id;
    return m_launcher && m_launcher(arguments + more);
}

void AccountProfiles::copyPreferences(const QString& id) const {
    const QString organization = QCoreApplication::organizationName();
    QSettings target(QSettings::defaultFormat(), QSettings::UserScope, organization, profileName(id));
    if (!target.allKeys().isEmpty()) return;
    static const QStringList groups{QStringLiteral("appearance/"), QStringLiteral("legal/"),   QStringLiteral("mediaArchive/"),
                                    QStringLiteral("privacy/"),    QStringLiteral("render/"),  QStringLiteral("settings/"),
                                    QStringLiteral("sound/"),      QStringLiteral("storage/"), QStringLiteral("notifications/quiet")};
    const QSettings source;
    for (const QString& key : source.allKeys()) {
        if (key.startsWith(QStringLiteral("settings/update")) || key == QStringLiteral("settings/hiddenUnreadDismissedAt")) continue;
        if (std::ranges::any_of(groups, [&key](const QString& group) { return key.startsWith(group); }))
            target.setValue(key, source.value(key));
    }
}

void AccountProfiles::signedIn(const QString& uid, const QString& name, const QString& avatar) {
    AccountEntry next = m_own;
    next.uid = uid;
    next.name = name;
    next.avatar = avatar;
    next.open = true;
    if (next == m_own) return;
    const bool newAccount = uid != m_own.uid;
    m_own = next;
    m_dirty = true;
    if (!newAccount) {
        m_save.start();
        return;
    }
    save();
    for (const AccountEntry& entry : std::as_const(m_entries)) {
        if (entry.id != m_ownId && entry.uid == uid && entry.open) emit alreadySignedIn(entry.name);
    }
}

void AccountProfiles::signedOut() {
    m_own = {};
    m_own.id = m_ownId;
    m_dirty = true;
    save();
}

void AccountProfiles::setUnread(int unread) {
    if (m_own.uid.isEmpty() || m_own.unread == unread) return;
    m_own.unread = unread;
    m_dirty = true;
    m_save.start();
}

void AccountProfiles::setOpen(bool open) {
    if (m_own.uid.isEmpty() || m_own.open == open) return;
    m_own.open = open;
    m_dirty = true;
    save();
}

void AccountProfiles::startOpened(bool hidden) {
    for (const AccountEntry& entry : std::as_const(m_entries)) {
        if (entry.id == m_ownId || entry.uid.isEmpty() || !entry.open) continue;
        launch(entry.id, hidden ? QStringList{QStringLiteral("--hidden")} : QStringList{});
    }
}

QString AccountProfiles::instanceId(const QString& id) const {
    return dataRoot() + QLatin1Char('/') + profileName(id);
}

void AccountProfiles::quitOthers() {
    for (const QString& id : profileIds()) {
        if (id != m_ownId) SingleInstance(instanceId(id)).askToQuit();
    }
}

bool AccountProfiles::waitUntilOthersClosed(int timeoutMs) const {
    const QDeadlineTimer deadline(timeoutMs);
    return std::ranges::all_of(profileIds(), [this, &deadline](const QString& id) {
        return id == m_ownId || SingleInstance(instanceId(id)).waitUntilClosed(int(deadline.remainingTime()));
    });
}

void AccountProfiles::reload() {
    QList<AccountEntry> entries = readEntries(m_file);
    if (entries == m_entries) return;
    m_entries = std::move(entries);
    emit changed();
}

void AccountProfiles::save() {
    m_save.stop();
    QLockFile lock(m_file + QStringLiteral(".lock"));
    if (!lock.tryLock(kLockTimeoutMs)) {
        m_save.start();
        return;
    }
    QList<AccountEntry> entries = readEntries(m_file);
    const auto own = std::ranges::find(entries, m_ownId, &AccountEntry::id);
    if (own == entries.end()) entries.append(m_own);
    else *own = m_own;
    std::ranges::sort(entries, {}, [](const AccountEntry& entry) { return entry.id.toInt(); });
    m_dirty = !writeEntries(m_file, entries);
    m_entries = std::move(entries);
    emit changed();
}

}
