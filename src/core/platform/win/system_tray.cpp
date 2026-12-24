#include "system_tray.h"

namespace Zalos::Core::Platform {

SystemTrayController::SystemTrayController(QObject* parent) : QObject(parent) {
    s_instance = this;
    QObject::connect(this, &QObject::destroyed, [](QObject* gone) {
        if (static_cast<QObject*>(s_instance) == gone) s_instance = nullptr;
    });
}

SystemTrayController::~SystemTrayController() = default;

void SystemTrayController::seedAvailabilitySync() {}
void SystemTrayController::registerWithWatcher() {}
void SystemTrayController::showMessage(const QString&, const QString&) {}
void SystemTrayController::setUnreadCount(int, bool, bool) {}
void SystemTrayController::setOffline(bool offline) { m_offline = offline; }
void SystemTrayController::setIconAppearance(bool, bool) {}
void SystemTrayController::setAntiPeeking(bool on) { m_antiPeeking = on; }
void SystemTrayController::setHideStrangers(bool) {}
void SystemTrayController::setNotificationsEnabled(bool on) { m_notificationsEnabled = on; }
void SystemTrayController::setLocked(bool locked) { m_locked = locked; }
void SystemTrayController::setLanguage(const QString& lang) { m_language = lang; }
void SystemTrayController::setWindowVisible(bool visible) { m_windowVisible = visible; }
void SystemTrayController::setCallState(const QString&, const QString&, bool, bool, bool, bool, bool) {}
void SystemTrayController::shutdown() {}

}
