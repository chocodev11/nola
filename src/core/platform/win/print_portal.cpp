#include "print_portal.h"

namespace Zalos::Core::Platform {

PrintPortal::PrintPortal(QObject* parent) : QObject(parent) {}
PrintPortal::~PrintPortal() = default;

void PrintPortal::print(const QImage&, const QString&) { emit finished(Result::Failed); }
void PrintPortal::onPrepareResponse(uint, const QVariantMap&) {}
void PrintPortal::onPrintResponse(uint, const QVariantMap&) {}

}
