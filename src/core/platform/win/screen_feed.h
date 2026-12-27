#pragma once

#include "record_helper.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QVideoFrame>

#include <functional>
#include <memory>

class QTimer;

namespace Zalos::Core::Platform {

namespace Record {
class Scaler;
}

class ScreenFeed : public QObject {
public:
    using Fit = std::function<QSize(QSize source)>;
    using Picture = std::function<void(const QVideoFrame& picture, bool fresh)>;
    using Lost = std::function<void(ScreenFeed* feed)>;

    ScreenFeed(QPoint origin, Fit fit, Picture picture, Lost lost);
    ~ScreenFeed() override;

    void start(int intervalMs);
    void setInterval(int intervalMs);

private:
    void tick();
    bool open(void* monitor);
    bool draw(QSize size);
    void retry();
    void giveUp();
    void close();

    QPoint m_origin;
    Fit m_fit;
    Picture m_picture;
    Lost m_lost;
    QTimer* m_timer{nullptr};
    std::unique_ptr<Record::Screen> m_screen;
    std::unique_ptr<Record::Scaler> m_scaler;
    Record::Frame m_frame;
    QVideoFrame m_drawn;
    QElapsedTimer m_clock;
    void* m_monitor{nullptr};
    qint64 m_openedMs{0};
    qint64 m_tickMs{0};
    int m_failures{0};
    bool m_com{false};
};

}
