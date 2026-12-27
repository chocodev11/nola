// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "sink.h"
#include "wasapi_com.h"

#include <utility>

namespace zcall::audio {

class WasapiSink : public Sink {
public:
    explicit WasapiSink(const MaybeName& device);
    ~WasapiSink() override;
    bool write(const int16_t* pcm, int samples, std::string* error) override;
    void close() override;
    void abort() override;
    bool paced() const override { return true; }
    std::optional<double> latencyMs() override;
    void switchTo(const MaybeName& device);
    std::pair<std::string, int> playing();

private:
    void open();
    void release();
    void lose(const std::string& why);

    std::mutex m_lock;
    MaybeName m_chosen;
    bool m_switch{false};
    std::string m_id;
    int m_generation{0};
    std::atomic<bool> m_abort{false};
    HANDLE m_event;
    ComPtr<IAudioClient> m_client;
    ComPtr<IAudioRenderClient> m_render;
    UINT32 m_queue{0};
    bool m_follow{false};
    bool m_faulted{false};
    double m_checked{0};
};

}
