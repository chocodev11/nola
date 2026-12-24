#include "background_portal.h"

namespace Zalos::Core::Platform {

BackgroundPortal::BackgroundPortal(QObject* parent) : QObject(parent) {}

bool BackgroundPortal::inFlatpak() { return false; }
void BackgroundPortal::requestAutostart(bool, const QString&) { emit finished(false, false); }
void BackgroundPortal::onResponse(uint, const QVariantMap&) {}

}
