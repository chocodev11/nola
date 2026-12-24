#include "theme_manager.h"
#include "theme_manager_p.h"
#include "app_settings.h"

#include <QGuiApplication>
#include <QStyleHints>

namespace Zalos::Core::Platform {

namespace ThemeDetail {
bool isKdeSession() { return false; }
}

const QByteArray& ThemeManager::kdeGlobals() { return m_kdeGlobals; }

void ThemeManager::initSystemThemeDetection() {
    detectGnomeOrPortalTheme();
    detectSystemAccentColor();
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            &ThemeManager::detectGnomeOrPortalTheme);
}

void ThemeManager::detectGnomeOrPortalTheme() {
    applyPortalDarkMode(QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
}

void ThemeManager::applyPortalDarkMode(bool dark) {
    m_systemIsDark = dark;
    AppSettings::setValue("appearance/cachedSystemDark", m_systemIsDark);
    if (m_themeMode == 2) setDarkMode(m_systemIsDark);
    refreshSystemPreview();
}

void ThemeManager::detectSystemAccentColor() {
    applySystemAccentColor(QGuiApplication::palette().color(QPalette::Highlight));
}

void ThemeManager::applySystemAccentColor(const QColor& accent) {
    if (!accent.isValid() || accent == m_systemAccentColor) return;
    m_systemAccentColor = accent;
    emit systemAccentColorChanged(m_systemAccentColor);
    if (m_themeMode == 2) notifyThemeColorsChanged();
}

void ThemeManager::detectSystemFont() {}
void ThemeManager::detectWindowButtonLayout() {}
void ThemeManager::detectKdeTheme() {}
void ThemeManager::onPortalSettingChanged(const QString&, const QString&) {}
void ThemeManager::onPortalSettingChanged(const QString&, const QString&, const QVariant&) {}

}
