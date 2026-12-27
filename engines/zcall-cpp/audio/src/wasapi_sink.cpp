// SPDX-License-Identifier: BSD-3-Clause
#include "wasapi_sink.h"

#include "log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace zcall::audio {

namespace {
constexpr int kBufferMs = 100;
constexpr DWORD kStallMs = 500;
constexpr double kRetrySec = 0.5;
constexpr double kDefaultSec = 1.0;
}

WasapiSink::WasapiSink(const MaybeName& device)
    : m_chosen(device), m_event(::CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    open();
}

WasapiSink::~WasapiSink() {
    release();
    ::CloseHandle(m_event);
}

void WasapiSink::open() {
    m_checked = monoSeconds();
    MaybeName chosen;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_chosen = present(m_chosen, "sinks");
        chosen = m_chosen;
    }
    const std::string id = chosen ? *chosen : defaultDevice(eRender);
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 frames = 0;
    HRESULT hr = openStream(id, kBufferMs, m_event, client);
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&frames);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
    if (SUCCEEDED(hr)) hr = client->Start();
    if (FAILED(hr)) {
        lose(errorText(hr));
        return;
    }
    m_client = client;
    m_render = render;
    m_queue = std::min<UINT32>(frames, PulseOut::kLatencyMs * kSamplesPerMs);
    m_follow = !chosen;
    m_faulted = false;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_id = id;
        ++m_generation;
    }
    logLine(fmt("player: WASAPI %s, %d ms queued, buffer %d ms", deviceName(id).c_str(),
                static_cast<int>(m_queue) / kSamplesPerMs, static_cast<int>(frames) / kSamplesPerMs));
}

void WasapiSink::release() {
    if (!m_client) return;
    m_client->Stop();
    m_render.Reset();
    m_client.Reset();
    std::lock_guard<std::mutex> lock(m_lock);
    m_id.clear();
    ++m_generation;
}

void WasapiSink::lose(const std::string& why) {
    release();
    m_checked = monoSeconds();
    if (!m_faulted) fault("speaker", why);
    m_faulted = true;
}

void WasapiSink::switchTo(const MaybeName& device) {
    std::lock_guard<std::mutex> lock(m_lock);
    m_chosen = device;
    m_switch = true;
}

std::pair<std::string, int> WasapiSink::playing() {
    std::lock_guard<std::mutex> lock(m_lock);
    return {m_id, m_generation};
}

bool WasapiSink::write(const int16_t* pcm, int samples, std::string*) {
    joinProAudio();
    bool switched = false;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        switched = std::exchange(m_switch, false);
    }
    const double now = monoSeconds();
    if (switched) {
        release();
        open();
    } else if (!m_client) {
        if (now - m_checked >= kRetrySec) open();
    } else if (m_follow && now - m_checked >= kDefaultSec) {
        m_checked = now;
        if (defaultDevice(eRender) != playing().first) {
            release();
            open();
        }
    }

    int done = 0;
    while (m_client && done < samples && !m_abort.load()) {
        UINT32 queued = 0;
        HRESULT hr = m_client->GetCurrentPadding(&queued);
        if (FAILED(hr)) {
            lose(errorText(hr));
            break;
        }
        const UINT32 left = static_cast<UINT32>(samples - done);
        const UINT32 room = queued < m_queue ? m_queue - queued : 0;
        if (room < std::min(left, m_queue)) {
            if (::WaitForSingleObject(m_event, kStallMs) != WAIT_OBJECT_0) lose("the device stopped taking audio");
            continue;
        }
        const UINT32 n = std::min(left, room);
        BYTE* data = nullptr;
        hr = m_render->GetBuffer(n, &data);
        if (SUCCEEDED(hr)) {
            const bool quiet = silent.load();
            if (!quiet) std::memcpy(data, pcm + done, n * sizeof(int16_t));
            hr = m_render->ReleaseBuffer(n, quiet ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        }
        if (FAILED(hr)) {
            lose(errorText(hr));
            break;
        }
        done += static_cast<int>(n);
    }
    if (!m_client) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return true;
}

std::optional<double> WasapiSink::latencyMs() {
    UINT32 queued = 0;
    if (!m_client || FAILED(m_client->GetCurrentPadding(&queued))) return std::nullopt;
    return static_cast<double>(queued) / kSamplesPerMs;
}

void WasapiSink::abort() {
    m_abort.store(true);
    ::SetEvent(m_event);
}

void WasapiSink::close() { release(); }

}
