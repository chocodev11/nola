#pragma once

#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QString>

#include <memory>
#include <optional>

namespace Zalos::Core::Platform::Record {

constexpr qint64 kSecond = 10'000'000;
constexpr int kSampleRate = 48000;
constexpr int kDefaultFps = 15;
constexpr int kDefaultBitrate = 1'200'000;

struct Movie {
    QSize size;
    qint64 duration{0};
    bool h264{false};
    bool audio{false};
    bool aac{false};
};

class Mp4Writer {
public:
    Mp4Writer();
    ~Mp4Writer();

    bool open(const QString& path, QSize size, int fps, int bitrate, bool audio);
    bool video(qint64 at, const QImage& frame);
    bool audio(qint64 at, const QByteArray& pcm);
    bool finish(qint64 end);

private:
    struct State;
    std::unique_ptr<State> m_state;
};

std::optional<Movie> probe(const QString& path);
bool trim(const QString& input, const QString& output, qint64 from, qint64 to);

}
