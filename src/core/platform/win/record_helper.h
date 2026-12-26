#pragma once

#include <QByteArray>
#include <QCborMap>
#include <QImage>
#include <QSize>

#include <functional>
#include <memory>

namespace Zalos::Core::Platform {
class HelperChannel;
}

namespace Zalos::Core::Platform::Record {

class Screen {
public:
    enum class Grab { Fresh, Same, Gone };

    virtual ~Screen() = default;
    virtual QSize size() const = 0;
    virtual Grab grab(QImage& into) = 0;
};

class Microphone {
public:
    virtual ~Microphone() = default;
    virtual QByteArray read() = 0;
};

struct Devices {
    std::function<std::unique_ptr<Screen>(const QCborMap& request)> screen;
    std::function<std::unique_ptr<Microphone>()> microphone;
};

QSize outputSize(QSize source);
int serve(HelperChannel& channel, const Devices& devices);
int recordHelper(int argc, char* argv[], HelperChannel& channel);

}
