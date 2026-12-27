// SPDX-License-Identifier: BSD-3-Clause
#include "wasapi_mic.h"

#include "clip_guard.h"
#include "log.h"

#include <algorithm>

#include <mediaobj.h>
#include <propsys.h>
#include <uuids.h>
#include <wmcodecdsp.h>

namespace zcall::audio {

struct Capture {
    virtual ~Capture() = default;
    virtual HRESULT read(std::vector<int16_t>& out, HANDLE wake) = 0;
    std::string device;
    int speaker{0};
    bool echoCancelled{false};
};

namespace {

constexpr int kBufferMs = 200;
constexpr DWORD kEventWaitMs = 200;
constexpr DWORD kEchoPollMs = 10;
constexpr double kEchoStallSec = 2.0;
constexpr double kDeviceCheckSec = 1.0;
constexpr LONG kSingleChannelAec = 0;

class PlainCapture : public Capture {
public:
    ~PlainCapture() override {
        if (m_client) m_client->Stop();
        m_service.Reset();
        m_client.Reset();
        ::CloseHandle(m_event);
    }

    HRESULT open(const std::string& id, UINT32* frames) {
        HRESULT hr = openStream(id, kBufferMs, m_event, m_client);
        if (SUCCEEDED(hr)) hr = m_client->GetBufferSize(frames);
        if (SUCCEEDED(hr)) hr = m_client->GetService(IID_PPV_ARGS(&m_service));
        if (SUCCEEDED(hr)) hr = m_client->Start();
        return hr;
    }

    HRESULT read(std::vector<int16_t>& out, HANDLE wake) override {
        const HANDLE handles[]{m_event, wake};
        ::WaitForMultipleObjects(2, handles, FALSE, kEventWaitMs);
        for (;;) {
            UINT32 next = 0;
            HRESULT hr = m_service->GetNextPacketSize(&next);
            if (FAILED(hr) || next == 0) return hr;
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = m_service->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) return hr;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                out.insert(out.end(), frames, int16_t(0));
            } else {
                const auto* pcm = reinterpret_cast<const int16_t*>(data);
                out.insert(out.end(), pcm, pcm + frames);
            }
            hr = m_service->ReleaseBuffer(frames);
            if (FAILED(hr)) return hr;
        }
    }

private:
    HANDLE m_event{::CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    ComPtr<IAudioClient> m_client;
    ComPtr<IAudioCaptureClient> m_service;
};

class OutputBuffer : public IMediaBuffer {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid != __uuidof(IUnknown) && iid != __uuidof(IMediaBuffer)) return E_NOINTERFACE;
        *out = static_cast<IMediaBuffer*>(this);
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE SetLength(DWORD n) override {
        length = n;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMaxLength(DWORD* max) override {
        *max = sizeof data;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBufferAndLength(BYTE** buffer, DWORD* n) override {
        if (buffer) *buffer = data;
        if (n) *n = length;
        return S_OK;
    }

    DWORD length{0};
    alignas(int16_t) BYTE data[100 * kSamplesPerMs * sizeof(int16_t)];
};

const GUID kEchoProperties{0x6f52c567, 0x0360, 0x4bd2, {0x96, 0x17, 0xcc, 0xbf, 0x14, 0x21, 0xc9, 0x39}};

enum EchoProperty : DWORD {
    SystemMode = 2,
    SourceMode = 3,
    DeviceIndexes = 4,
    FeatureMode = 5,
    NoiseSuppression = 8,
    GainControl = 9,
    GainBounder = 21,
};

HRESULT setProperty(IPropertyStore* properties, DWORD pid, VARTYPE type, LONG value) {
    const PROPERTYKEY key{kEchoProperties, pid};
    PROPVARIANT v;
    ::PropVariantInit(&v);
    v.vt = type;
    if (type == VT_BOOL) v.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    else v.lVal = value;
    return properties->SetValue(key, v);
}

class EchoCapture : public Capture {
public:
    EchoCapture() { echoCancelled = true; }
    ~EchoCapture() override {
        if (m_dmo) m_dmo->FreeStreamingResources();
    }

    HRESULT open(int capture, int render, bool noiseSuppression) {
        HRESULT hr = ::CoCreateInstance(__uuidof(CWMAudioAEC), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_dmo));
        ComPtr<IPropertyStore> properties;
        if (SUCCEEDED(hr)) hr = m_dmo.As(&properties);
        const struct {
            EchoProperty pid;
            VARTYPE type;
            LONG value;
        } settings[]{
            {SystemMode, VT_I4, kSingleChannelAec},
            {SourceMode, VT_BOOL, 1},
            {DeviceIndexes, VT_I4, static_cast<LONG>((render << 16) | (capture & 0xffff))},
            {FeatureMode, VT_BOOL, 1},
            {GainControl, VT_BOOL, 0},
            {NoiseSuppression, VT_I4, noiseSuppression ? 1 : 0},
            {GainBounder, VT_BOOL, 0},
        };
        for (const auto& s : settings)
            if (SUCCEEDED(hr)) hr = setProperty(properties.Get(), s.pid, s.type, s.value);
        WAVEFORMATEX wave = kVoiceFormat;
        DMO_MEDIA_TYPE type{};
        type.majortype = MEDIATYPE_Audio;
        type.subtype = MEDIASUBTYPE_PCM;
        type.bFixedSizeSamples = TRUE;
        type.formattype = FORMAT_WaveFormatEx;
        type.cbFormat = sizeof wave;
        type.pbFormat = reinterpret_cast<BYTE*>(&wave);
        if (SUCCEEDED(hr)) hr = m_dmo->SetOutputType(0, &type, 0);
        if (SUCCEEDED(hr)) hr = m_dmo->AllocateStreamingResources();
        return hr;
    }

    HRESULT read(std::vector<int16_t>& out, HANDLE wake) override {
        ::WaitForSingleObject(wake, kEchoPollMs);
        DMO_OUTPUT_DATA_BUFFER output{&m_buffer, 0, 0, 0};
        do {
            m_buffer.length = 0;
            output.dwStatus = 0;
            DWORD status = 0;
            const HRESULT hr = m_dmo->ProcessOutput(0, 1, &output, &status);
            if (FAILED(hr)) return hr;
            const auto* pcm = reinterpret_cast<const int16_t*>(m_buffer.data);
            out.insert(out.end(), pcm, pcm + m_buffer.length / sizeof(int16_t));
        } while (output.dwStatus & DMO_OUTPUT_DATA_BUFFERF_INCOMPLETE);
        return S_OK;
    }

private:
    OutputBuffer m_buffer;
    ComPtr<IMediaObject> m_dmo;
};

}

Mic::Mic(MaybeName source, WasapiSink* speaker, bool echoCancel, bool noiseSuppression)
    : m_source(std::move(source)), m_wake(::CreateEventW(nullptr, FALSE, FALSE, nullptr)), m_speaker(speaker),
      m_echoCancel(echoCancel), m_noiseSuppression(noiseSuppression) {}

Mic::~Mic() {
    m_capture.reset();
    ::CloseHandle(m_wake);
}

void Mic::switchTo(const MaybeName& source) {
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_source = source;
        m_switched = true;
    }
    ::SetEvent(m_wake);
}

void Mic::close() {
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_closed = true;
    }
    ::SetEvent(m_wake);
}

bool Mic::closed() {
    std::lock_guard<std::mutex> lock(m_lock);
    return m_closed;
}

void Mic::recover() { m_broken = false; }

void Mic::markFault(const std::string& why) {
    if (!m_faulted) fault("mic", why);
    m_faulted = true;
}

bool Mic::open() {
    MaybeName source;
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_source = present(m_source, "sources");
        source = m_source;
    }
    const std::string id = source ? *source : defaultDevice(eCapture);
    const auto speaker = m_speaker ? m_speaker->playing() : std::pair<std::string, int>{};
    const std::pair<std::string, int> choice{id, speaker.second};

    if (m_echoCancel && !id.empty() && !speaker.first.empty() && m_noEcho != choice) {
        const int capture = deviceIndex(eCapture, id);
        const int render = deviceIndex(eRender, speaker.first);
        auto echo = std::make_unique<EchoCapture>();
        const HRESULT hr = capture >= 0 && render >= 0 ? echo->open(capture, render, m_noiseSuppression)
                                                       : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        if (SUCCEEDED(hr)) {
            logLine("mic: WASAPI echo cancelling, " + deviceName(id) + " with " + deviceName(speaker.first)
                    + fmt(", read every %lu ms", kEchoPollMs));
            m_capture = std::move(echo);
        } else {
            logLine("mic: echo cancelling unavailable (" + errorText(hr) + "), capturing without it");
            m_noEcho = choice;
        }
    }
    if (!m_capture) {
        auto plain = std::make_unique<PlainCapture>();
        UINT32 frames = 0;
        const HRESULT hr = plain->open(id, &frames);
        if (FAILED(hr)) {
            markFault(errorText(hr));
            return false;
        }
        logLine(fmt("mic: WASAPI %s, buffer %d ms", deviceName(id).c_str(), static_cast<int>(frames) / kSamplesPerMs));
        m_capture = std::move(plain);
    }
    m_capture->device = id;
    m_capture->speaker = speaker.second;
    m_pending.clear();
    m_heard = m_checked = monoSeconds();
    if (guard && guard->source() != MaybeName(id)) {
        guard->setSource(id);
        guard->announce();
        guard->announceMode();
    }
    return true;
}

bool Mic::nextFrame(int16_t* out) {
    joinProAudio();
    for (;;) {
        bool switched = false;
        bool followDefault = false;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (m_closed) return false;
            switched = std::exchange(m_switched, false);
            followDefault = !m_source;
        }
        if (switched) {
            m_capture.reset();
            m_broken = false;
        }
        if (m_broken) return false;
        if (m_capture) {
            bool moved = m_speaker && m_speaker->playing().second != m_capture->speaker;
            if (!moved && monoSeconds() - m_checked >= kDeviceCheckSec) {
                m_checked = monoSeconds();
                moved = followDefault ? defaultDevice(eCapture) != m_capture->device
                                      : deviceIndex(eCapture, m_capture->device) < 0;
            }
            if (moved) m_capture.reset();
        }
        if (!m_capture && !open()) {
            m_broken = true;
            return false;
        }
        if (m_pending.size() >= static_cast<size_t>(kFrame)) break;

        const size_t had = m_pending.size();
        const HRESULT hr = m_capture->read(m_pending, m_wake);
        const double now = monoSeconds();
        if (m_pending.size() > had) m_heard = now;
        const bool echo = m_capture->echoCancelled;
        if (SUCCEEDED(hr) && (!echo || now - m_heard < kEchoStallSec)) continue;

        const std::string why = FAILED(hr) ? errorText(hr) : std::string("no audio for 2 s");
        if (echo) {
            logLine("mic: echo cancelling stopped (" + why + "), capturing without it");
            m_noEcho = {m_capture->device, m_capture->speaker};
            m_capture.reset();
            continue;
        }
        m_capture.reset();
        markFault(why);
        m_broken = true;
        return false;
    }

    std::copy_n(m_pending.begin(), kFrame, out);
    m_pending.erase(m_pending.begin(), m_pending.begin() + kFrame);
    const double now = monoSeconds();
    if (m_lastFrame >= 0) {
        const double gap = now - m_lastFrame;
        if (gap > gapMax.load()) gapMax.store(gap);
        if (gap > 0.06) gaps.fetch_add(1);
    }
    m_lastFrame = now;
    if (std::exchange(m_faulted, false)) logLine("mic: capture resumed");
    return true;
}

}
