#include "record_helper.h"

#include "platform/helper_process.h"
#include "record_capture.h"
#include "record_media.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <utility>

#include <windows.h>
#include <roapi.h>

namespace Zalos::Core::Platform::Record {

namespace {

using Clock = std::chrono::steady_clock;

constexpr qint64 kMillisecond = kSecond / 1000;
constexpr DWORD kPollMs = 10;

qint64 ticks(Clock::duration span) {
    return std::chrono::duration_cast<std::chrono::duration<qint64, std::ratio<1, kSecond>>>(span).count();
}

void fail(HelperChannel& channel, const QString& code) {
    channel.write({{QStringLiteral("event"), QStringLiteral("error")}, {QStringLiteral("code"), code}});
}

QImage fit(const QImage& frame, QSize output) {
    if (frame.size() == output) return frame;
    QImage picture = frame;
    if (frame.width() > output.width() + 1 || frame.height() > output.height() + 1) {
        picture = frame.scaled(output, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    }
    QImage canvas(output, QImage::Format_RGB32);
    canvas.fill(Qt::black);
    const QSize inner = picture.size().boundedTo(output);
    const int left = (output.width() - inner.width()) / 2;
    const int top = (output.height() - inner.height()) / 2;
    for (int y = 0; y < inner.height(); ++y) {
        std::memcpy(canvas.scanLine(top + y) + left * 4, picture.constScanLine(y), static_cast<size_t>(inner.width()) * 4);
    }
    return canvas;
}

class Take {
public:
    static std::unique_ptr<Take> start(HelperChannel& channel, const Devices& devices, const QCborMap& request) {
        auto take = std::unique_ptr<Take>(new Take(channel));
        take->m_screen = devices.screen(request);
        if (!take->m_screen) {
            fail(channel, QStringLiteral("source"));
            return nullptr;
        }
        if (request[QStringLiteral("mic")].toBool()) take->m_microphone = devices.microphone();
        const int fps = static_cast<int>(std::clamp<qint64>(request[QStringLiteral("fps")].toInteger(kDefaultFps), 1, 30));
        const int bitrate = static_cast<int>(request[QStringLiteral("bitrate")].toInteger(kDefaultBitrate));
        take->m_path = request[QStringLiteral("output")].toString();
        take->m_output = outputSize(take->m_screen->size());
        take->m_writer.emplace();
        if (!take->m_writer->open(take->m_path, take->m_output, fps, bitrate, take->m_microphone != nullptr)) {
            take->m_writer.reset();
            QFile::remove(take->m_path);
            fail(channel, QStringLiteral("encoder"));
            return nullptr;
        }
        take->m_limit = request[QStringLiteral("maxSeconds")].toInteger() * kSecond;
        take->m_interval = std::chrono::microseconds(1'000'000 / fps);
        take->m_started = take->m_due = Clock::now();
        channel.write({{QStringLiteral("event"), QStringLiteral("started")},
                       {QStringLiteral("width"), take->m_output.width()},
                       {QStringLiteral("height"), take->m_output.height()},
                       {QStringLiteral("mic"), take->m_microphone != nullptr}});
        return take;
    }

    Clock::time_point due() const { return m_due; }

    bool tick() {
        const Clock::time_point now = Clock::now();
        m_due += m_interval;
        if (m_due < now) m_due = now + m_interval;
        const qint64 at = elapsed(now);
        const QByteArray pcm = m_microphone ? m_microphone->read() : QByteArray();
        const Screen::Grab grab = m_screen->grab(m_next);
        const bool changed = grab == Screen::Grab::Fresh && m_next != m_last;
        if (changed) {
            std::swap(m_next, m_last);
            m_picture = fit(m_last, m_output);
        }
        if (grab == Screen::Grab::Gone) {
            finish(true, false);
            return false;
        }
        if (m_pausedAt) return true;
        if (m_limit > 0 && at >= m_limit) {
            finish(true, true);
            return false;
        }
        if (!m_picture.isNull() && (changed || at - m_writtenAt >= kSecond)) {
            if (!m_writer->video(at, m_picture)) return broken();
            m_writtenAt = at;
        }
        if (!pcm.isEmpty()) {
            const qint64 samples = pcm.size() / 2;
            if (m_samples == 0) m_soundStart = std::max<qint64>(0, at - samples * kSecond / kSampleRate);
            if (!m_writer->audio(m_soundStart + m_samples * kSecond / kSampleRate, pcm)) return broken();
            m_samples += samples;
        }
        if (at - m_reportedAt >= kSecond / 2) {
            m_reportedAt = at;
            m_channel.write({{QStringLiteral("event"), QStringLiteral("progress")},
                             {QStringLiteral("ms"), at / kMillisecond},
                             {QStringLiteral("bytes"), QFileInfo(m_path).size()}});
        }
        return true;
    }

    void pause() {
        if (!m_pausedAt) m_pausedAt = Clock::now();
    }

    void resume() {
        if (!m_pausedAt) return;
        m_paused += Clock::now() - *m_pausedAt;
        m_pausedAt.reset();
        m_writtenAt = -kSecond;
    }

    void finish(bool keep, bool limit) {
        const qint64 end = elapsed(Clock::now());
        const bool saved = keep && m_writer->finish(end);
        m_writer.reset();
        if (!saved) QFile::remove(m_path);
        if (keep && !saved) {
            fail(m_channel, QStringLiteral("write"));
            return;
        }
        m_channel.write({{QStringLiteral("event"), QStringLiteral("stopped")},
                         {QStringLiteral("cancelled"), !keep},
                         {QStringLiteral("path"), m_path},
                         {QStringLiteral("durationMs"), end / kMillisecond},
                         {QStringLiteral("bytes"), QFileInfo(m_path).size()},
                         {QStringLiteral("width"), m_output.width()},
                         {QStringLiteral("height"), m_output.height()},
                         {QStringLiteral("limit"), limit}});
    }

private:
    explicit Take(HelperChannel& channel) : m_channel(channel) {}

    qint64 elapsed(Clock::time_point now) const { return ticks(m_pausedAt.value_or(now) - m_started - m_paused); }

    bool broken() {
        m_writer.reset();
        QFile::remove(m_path);
        fail(m_channel, QStringLiteral("write"));
        return false;
    }

    HelperChannel& m_channel;
    std::unique_ptr<Screen> m_screen;
    std::unique_ptr<Microphone> m_microphone;
    std::optional<Mp4Writer> m_writer;
    QString m_path;
    QSize m_output;
    QImage m_next;
    QImage m_last;
    QImage m_picture;
    Clock::time_point m_started;
    Clock::time_point m_due;
    Clock::duration m_interval{};
    Clock::duration m_paused{};
    std::optional<Clock::time_point> m_pausedAt;
    qint64 m_limit{0};
    qint64 m_writtenAt{0};
    qint64 m_soundStart{0};
    qint64 m_samples{0};
    qint64 m_reportedAt{0};
};

void trimFile(HelperChannel& channel, const QCborMap& command) {
    const QString output = command[QStringLiteral("output")].toString();
    if (!trim(command[QStringLiteral("input")].toString(), output,
              command[QStringLiteral("startMs")].toInteger() * kMillisecond,
              command[QStringLiteral("endMs")].toInteger() * kMillisecond)) {
        QFile::remove(output);
        fail(channel, QStringLiteral("trim"));
        return;
    }
    const std::optional<Movie> movie = probe(output);
    channel.write({{QStringLiteral("event"), QStringLiteral("trimmed")},
                   {QStringLiteral("path"), output},
                   {QStringLiteral("durationMs"), movie ? movie->duration / kMillisecond : 0},
                   {QStringLiteral("bytes"), QFileInfo(output).size()}});
}

}

QSize outputSize(QSize source) {
    const QSize bound = source.width() >= source.height() ? QSize(1920, 1080) : QSize(1080, 1920);
    if (source.width() > bound.width() || source.height() > bound.height()) source.scale(bound, Qt::KeepAspectRatio);
    return {std::max(64, source.width() & ~1), std::max(64, source.height() & ~1)};
}

int serve(HelperChannel& channel, const Devices& devices) {
    std::setvbuf(stdin, nullptr, _IONBF, 0);
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    std::unique_ptr<Take> take;
    for (;;) {
        DWORD waiting = 0;
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &waiting, nullptr)) break;
        if (waiting > 0) {
            const std::optional<QCborMap> command = channel.read();
            if (!command) break;
            const QString name = (*command)[QStringLiteral("cmd")].toString();
            if (name == QLatin1String("start") && !take) {
                take = Take::start(channel, devices, *command);
            } else if (name == QLatin1String("pause") && take) {
                take->pause();
            } else if (name == QLatin1String("resume") && take) {
                take->resume();
            } else if ((name == QLatin1String("stop") || name == QLatin1String("cancel")) && take) {
                take->finish(name == QLatin1String("stop"), false);
                take.reset();
            } else if (name == QLatin1String("trim")) {
                trimFile(channel, *command);
            }
            continue;
        }
        if (take && Clock::now() >= take->due()) {
            if (!take->tick()) take.reset();
            continue;
        }
        Sleep(kPollMs);
    }
    if (take) take->finish(true, false);
    return EXIT_SUCCESS;
}

int recordHelper(int, char*[], HelperChannel& channel) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return EXIT_FAILURE;
    return serve(channel, {openScreen, openMicrophone});
}

}
