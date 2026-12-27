// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "wasapi_sink.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace zcall::audio {

class ClipGuard;
struct Capture;

class Mic {
public:
    Mic(MaybeName source, WasapiSink* speaker, bool echoCancel, bool noiseSuppression);
    ~Mic();
    void switchTo(const MaybeName& source);
    void close();
    bool closed();
    void recover();
    bool nextFrame(int16_t* out);

    std::atomic<double> gapMax{0.0};
    std::atomic<int> gaps{0};
    std::shared_ptr<ClipGuard> guard;

private:
    bool open();
    void markFault(const std::string& why);

    std::mutex m_lock;
    MaybeName m_source;
    bool m_switched{false};
    bool m_closed{false};
    HANDLE m_wake;
    WasapiSink* m_speaker;
    bool m_echoCancel;
    bool m_noiseSuppression;
    std::unique_ptr<Capture> m_capture;
    std::pair<std::string, int> m_noEcho;
    std::vector<int16_t> m_pending;
    bool m_broken{false};
    bool m_faulted{false};
    double m_heard{0};
    double m_checked{0};
    double m_lastFrame{-1};
};

}
