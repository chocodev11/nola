#include "update_controller.h"

#include "platform/app_settings.h"
#include "models/text_fold.h"

#include <QRegularExpression>
#include <QVersionNumber>

namespace Zalos::Core::Network {

UpdateController::UpdateController(std::function<QString(const QString&, const QString&)> tr, QObject* parent)
    : QObject(parent), m_tr(std::move(tr)) {}

QString UpdateController::updateStatus() const {
    const QString vi = QStringLiteral("Chưa hỗ trợ tự động cập nhật.");
    return m_tr ? m_tr(vi, QStringLiteral("Automatic updates aren't available yet.")) : vi;
}

int UpdateController::compareVersions(const QString& a, const QString& b) {
    auto clean = [](const QString& s) {
        QString t = s.trimmed();
        if (t.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) t = t.mid(1);
        const int dash = t.indexOf(QLatin1Char('-'));
        if (dash >= 0) t.truncate(dash);
        return QVersionNumber::fromString(t);
    };
    return QVersionNumber::compare(clean(a), clean(b));
}

bool UpdateController::updateCheckDue(qint64 nowSec, qint64 lastSec, int hours, bool atStartup) {
    if (hours <= 0) return false;
    if (hours == 1) return atStartup;
    return lastSec <= 0 || nowSec - lastSec >= qint64(hours) * 3600;
}

int UpdateController::updateCheckHours() const {
    return Platform::AppSettings::value(QStringLiteral("settings/updateCheckHours"), 24).toInt();
}

void UpdateController::setUpdateCheckHours(int hours) {
    if (hours != 0 && hours != 1 && hours != 24 && hours != 168) return;
    if (hours == updateCheckHours()) return;
    Platform::AppSettings::setValue(QStringLiteral("settings/updateCheckHours"), hours);
    emit settingsChanged();
}

bool UpdateController::autoInstallUpdates() const {
    return Platform::AppSettings::value(QStringLiteral("settings/autoInstallUpdates"), false).toBool();
}

void UpdateController::setAutoInstallUpdates(bool on) {
    if (on == autoInstallUpdates()) return;
    Platform::AppSettings::setValue(QStringLiteral("settings/autoInstallUpdates"), on);
    emit settingsChanged();
}

bool UpdateController::updateManagedByStore() {
    return qEnvironmentVariableIsSet("SNAP") || qEnvironmentVariableIsSet("FLATPAK_ID");
}

bool UpdateController::updateBannerDue(bool available, bool busy, bool storeManaged, const QString& latest,
                                 const QString& dismissedVersion, qint64 dismissedAtSec, qint64 nowSec) {
    if (storeManaged) return false;
    if (busy) return true;
    if (!available || latest.isEmpty()) return false;
    return dismissedVersion != latest || nowSec - dismissedAtSec >= 3 * 24 * 3600;
}

QString UpdateController::whatsNewFor(const QString& lastRunVersion, const QString& currentVersion) {
    if (lastRunVersion.trimmed().isEmpty() || currentVersion.trimmed().isEmpty()) return QString();
    return compareVersions(currentVersion, lastRunVersion) > 0 ? currentVersion : QString();
}

QString UpdateController::releaseNotesText(const QString& markdown) {
    static const QRegularExpression link(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)"));
    static const QRegularExpression emphasis(QStringLiteral("(\\*\\*|__|`)"));
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s*"));
    static const QRegularExpression bullet(QStringLiteral("^\\s*[-*+]\\s+"));
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    QStringList lines;
    bool lastBlank = true;
    for (QString line : markdown.split(QLatin1Char('\n'))) {
        line.remove(QLatin1Char('\r'));
        line.replace(link, QStringLiteral("\\1"));
        line.remove(tag);
        line.remove(emphasis);
        line.remove(heading);
        if (line.contains(bullet)) line.replace(bullet, QStringLiteral("• "));
        line = line.trimmed();
        if (line == QLatin1String("---") || line == QLatin1String("***")) line.clear();
        if (line.isEmpty()) {
            if (!lastBlank) lines.append(QString());
            lastBlank = true;
            continue;
        }
        lines.append(line);
        lastBlank = false;
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    QString text = lines.join(QLatin1Char('\n'));
    constexpr int kMaxChars = 4000;
    if (text.size() > kMaxChars) text = Models::leftWhole(text, kMaxChars).trimmed() + QStringLiteral("…");
    return text;
}

}
