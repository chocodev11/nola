#include "screen_feed.h"

#include "record_capture.h"
#include "record_scaler.h"

#include <QCborMap>
#include <QTimer>
#include <QVideoFrameFormat>

#include <cstring>

#include <windows.h>
#include <objbase.h>

namespace Zalos::Core::Platform {

namespace {

constexpr qint64 kSleepGapMs = 5000;
constexpr qint64 kFirstPictureMs = 2000;
constexpr int kRetries = 30;
constexpr int kScalerFps = 30;

QVideoFrame nv12Frame(IMFSample* sample, QSize size) {
    Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    if (!sample || FAILED(sample->GetBufferByIndex(0, &buffer)) || FAILED(buffer->Lock(&data, nullptr, nullptr))) return {};
    QVideoFrameFormat format(size, QVideoFrameFormat::Format_NV12);
    format.setColorSpace(QVideoFrameFormat::ColorSpace_BT601);
    format.setColorRange(QVideoFrameFormat::ColorRange_Video);
    QVideoFrame frame(format);
    const bool mapped = frame.map(QVideoFrame::WriteOnly);
    if (mapped) {
        const size_t width = static_cast<size_t>(size.width());
        const BYTE* row = data;
        for (int plane = 0; plane < 2; ++plane) {
            for (int y = 0; y < size.height() >> plane; ++y, row += width) {
                std::memcpy(frame.bits(plane) + y * frame.bytesPerLine(plane), row, width);
            }
        }
        frame.unmap();
    }
    buffer->Unlock();
    return mapped ? frame : QVideoFrame();
}

}

ScreenFeed::ScreenFeed(QPoint origin, Fit fit, Picture picture, Lost lost)
    : m_origin(origin), m_fit(std::move(fit)), m_picture(std::move(picture)), m_lost(std::move(lost)) {}

ScreenFeed::~ScreenFeed() {
    close();
    if (m_com) CoUninitialize();
}

void ScreenFeed::start(int intervalMs) {
    m_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    m_clock.start();
    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, [this] { tick(); });
    m_timer->start(intervalMs);
    tick();
}

void ScreenFeed::setInterval(int intervalMs) {
    if (m_timer) m_timer->setInterval(intervalMs);
}

void ScreenFeed::tick() {
    const qint64 now = m_clock.elapsed();
    const bool slept = now - m_tickMs > kSleepGapMs;
    m_tickMs = now;
    const HMONITOR monitor = MonitorFromPoint({m_origin.x() + 1, m_origin.y() + 1}, MONITOR_DEFAULTTONULL);
    if (!monitor) return giveUp();
    if (m_screen && (slept || monitor != m_monitor)) close();
    if (!m_screen && !open(monitor)) return retry();
    const Record::Screen::Grab grab = m_screen->grab(m_frame);
    if (grab == Record::Screen::Grab::Gone) {
        close();
        return retry();
    }
    if (!m_frame.texture) {
        if (now - m_openedMs > kFirstPictureMs) giveUp();
        return;
    }
    const QSize size = m_fit(m_frame.area.size());
    const bool fresh = grab == Record::Screen::Grab::Fresh || size != m_drawn.size();
    if (fresh && !draw(size)) return retry();
    m_failures = 0;
    m_picture(m_drawn, fresh);
}

bool ScreenFeed::open(void* monitor) {
    if (!Record::media()) return false;
    m_monitor = monitor;
    m_openedMs = m_clock.elapsed();
    m_screen = Record::openScreen(
        {{QStringLiteral("monitor"), static_cast<qint64>(reinterpret_cast<quintptr>(monitor))}});
    return m_screen != nullptr;
}

bool ScreenFeed::draw(QSize size) {
    if (!m_scaler || size != m_drawn.size()) {
        m_scaler = Record::videoScaler(m_screen->device(), m_frame.area.size(), size, kScalerFps, true, true);
        if (!m_scaler) return false;
    }
    const QVideoFrame frame = nv12Frame(m_scaler->draw(m_frame).Get(), size);
    if (!frame.isValid()) return false;
    m_drawn = frame;
    return true;
}

void ScreenFeed::retry() {
    if (!m_drawn.isValid() || ++m_failures > kRetries) giveUp();
}

void ScreenFeed::giveUp() {
    m_timer->stop();
    close();
    m_lost(this);
}

void ScreenFeed::close() {
    m_frame = {};
    m_scaler.reset();
    m_screen.reset();
}

}
