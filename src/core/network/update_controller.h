#pragma once

#include <QtQml/qqmlregistration.h>

#include <QObject>
#include <QString>

#include <functional>

namespace Zalos::Core::Network {

class UpdateController : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(int updateCheckHours READ updateCheckHours WRITE setUpdateCheckHours NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool autoInstallUpdates READ autoInstallUpdates WRITE setAutoInstallUpdates NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString lastUpdateCheckText READ lastUpdateCheckText NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool inAppUpdateSupported READ inAppUpdateSupported NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString updateUrl READ updateUrl NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString updateStatus READ updateStatus NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString packageKind READ packageKind NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool canInAppUpdate READ canInAppUpdate NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool updatingApp READ updatingApp NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(qreal updateProgress READ updateProgress NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool updateInstalledRestartRequired READ updateInstalledRestartRequired NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString updateNotes READ updateNotes NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool updateBannerVisible READ updateBannerVisible NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool updateFailed READ updateFailed NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(bool updateManagedByStore READ updateManagedByStore CONSTANT FINAL)
    Q_PROPERTY(QString whatsNewVersion READ whatsNewVersion NOTIFY updateCheckChanged FINAL)
    Q_PROPERTY(QString whatsNewUrl READ whatsNewUrl NOTIFY updateCheckChanged FINAL)

public:
    explicit UpdateController(std::function<QString(const QString&, const QString&)> tr, QObject* parent = nullptr);

    bool updateAvailable() const { return false; }
    QString latestVersion() const { return {}; }
    QString updateUrl() const { return {}; }
    QString updateStatus() const;
    QString packageKind() const { return {}; }
    bool canInAppUpdate() const { return false; }
    bool inAppUpdateSupported() const { return false; }
    bool updatingApp() const { return false; }
    qreal updateProgress() const { return 0.0; }
    bool updateInstalledRestartRequired() const { return false; }
    QString updateNotes() const { return {}; }
    bool updateBannerVisible() const { return false; }
    bool updateFailed() const { return false; }
    static bool updateManagedByStore();
    QString whatsNewVersion() const { return {}; }
    QString whatsNewUrl() const { return {}; }
    QString lastUpdateCheckText() const { return {}; }

    Q_INVOKABLE void dismissUpdateBanner() {}
    Q_INVOKABLE void dismissWhatsNew() {}
    Q_INVOKABLE void checkForUpdates() { emit updateCheckChanged(); }
    Q_INVOKABLE void setUpdateCheckHours(int hours);
    Q_INVOKABLE void setAutoInstallUpdates(bool on);
    Q_INVOKABLE void installAvailableUpdate() {}

    static QString releaseNotesText(const QString& markdown);
    static bool updateBannerDue(bool available, bool busy, bool storeManaged, const QString& latest,
                                const QString& dismissedVersion, qint64 dismissedAtSec, qint64 nowSec);
    static QString whatsNewFor(const QString& lastRunVersion, const QString& currentVersion);
    static bool updateCheckDue(qint64 nowSec, qint64 lastSec, int hours, bool atStartup);
    static int compareVersions(const QString& a, const QString& b);

    int updateCheckHours() const;
    bool autoInstallUpdates() const;

signals:
    void updateCheckChanged();
    void settingsChanged();

private:
    std::function<QString(const QString&, const QString&)> m_tr;
};

}
