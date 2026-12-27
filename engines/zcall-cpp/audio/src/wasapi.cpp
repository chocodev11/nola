// SPDX-License-Identifier: BSD-3-Clause
#include "wasapi_com.h"

#include "log.h"
#include "subprocess.h"

#include <opus.h>

#include <atomic>
#include <cstdio>
#include <utility>

#include <avrt.h>
#include <io.h>
#include <mediaobj.h>
#include <propsys.h>
#include <wmcodecdsp.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>

namespace zcall::audio {

namespace {

std::atomic<bool> g_proAudio{false};

ComPtr<IMMDeviceEnumerator> enumerator() {
    ComPtr<IMMDeviceEnumerator> all;
    ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all));
    return all;
}

std::string narrow(const wchar_t* wide) {
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring widen(const std::string& s) {
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

std::string deviceId(IMMDevice* device) {
    wchar_t* id = nullptr;
    if (FAILED(device->GetId(&id))) return {};
    std::string out = narrow(id);
    ::CoTaskMemFree(id);
    return out;
}

}

std::string defaultDevice(EDataFlow flow) {
    ComPtr<IMMDevice> device;
    if (FAILED(enumerator()->GetDefaultAudioEndpoint(flow, eCommunications, &device))) return {};
    return deviceId(device.Get());
}

int deviceIndex(EDataFlow flow, const std::string& id) {
    ComPtr<IMMDeviceCollection> all;
    if (FAILED(enumerator()->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &all))) return -1;
    UINT count = 0;
    all->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (SUCCEEDED(all->Item(i, &device)) && deviceId(device.Get()) == id) return static_cast<int>(i);
    }
    return -1;
}

ComPtr<IMMDevice> openDevice(const std::string& id) {
    ComPtr<IMMDevice> device;
    if (!id.empty()) enumerator()->GetDevice(widen(id).c_str(), &device);
    return device;
}

std::string deviceName(const std::string& id) {
    const auto device = openDevice(id);
    ComPtr<IPropertyStore> properties;
    if (!device || FAILED(device->OpenPropertyStore(STGM_READ, &properties))) return id;
    PROPVARIANT value;
    ::PropVariantInit(&value);
    std::string name = id;
    if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
        name = narrow(value.pwszVal);
    ::PropVariantClear(&value);
    return name;
}

HRESULT openStream(const std::string& id, int bufferMs, HANDLE event, ComPtr<IAudioClient>& client) {
    const auto device = openDevice(id);
    if (!device) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    ComPtr<IAudioClient2> fresh;
    HRESULT hr = device->Activate(__uuidof(IAudioClient2), CLSCTX_ALL, nullptr, &fresh);
    if (FAILED(hr)) return hr;
    const AudioClientProperties properties{sizeof(AudioClientProperties), FALSE, AudioCategory_Communications,
                                           AUDCLNT_STREAMOPTIONS_NONE};
    hr = fresh->SetClientProperties(&properties);
    if (SUCCEEDED(hr))
        hr = fresh->Initialize(AUDCLNT_SHAREMODE_SHARED,
                               AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                                   | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                               bufferMs * 10000LL, 0, &kVoiceFormat, nullptr);
    if (SUCCEEDED(hr)) hr = fresh->SetEventHandle(event);
    if (SUCCEEDED(hr)) client = fresh;
    return hr;
}

std::string errorText(HRESULT hr) {
    if (hr == E_ACCESSDENIED) return "access refused: allow desktop apps to use the microphone in Windows privacy settings";
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return "no device";
    return fmt("error 0x%08lx", static_cast<unsigned long>(hr));
}

MaybeName present(const MaybeName& name, const std::string& kind) {
    if (!name || name->empty()) return std::nullopt;
    if (deviceIndex(kind == "sources" ? eCapture : eRender, *name) >= 0) return name;
    logLine(*name + " not found; using the default");
    return std::nullopt;
}

MaybeName fallbackMicSource(const MaybeName& chosen) {
    if (chosen) return chosen;
    const std::string id = defaultDevice(eCapture);
    if (id.empty()) return std::nullopt;
    return id;
}

void joinProAudio() {
    thread_local bool asked = false;
    if (asked) return;
    asked = true;
    DWORD task = 0;
    if (::AvSetMmThreadCharacteristicsW(L"Pro Audio", &task)) g_proAudio.store(true);
    else logLine(fmt("realtime: MMCSS refused (%lu)", ::GetLastError()));
}

std::string rtSummary() { return g_proAudio.load() ? "MMCSS Pro Audio" : "-"; }

int checkDeps() {
    std::printf("opus=%s\n", opus_get_version_string());
    for (const auto& [key, flow] : {std::pair{"output", eRender}, std::pair{"input", eCapture}}) {
        ComPtr<IAudioClient> client;
        const auto device = openDevice(defaultDevice(flow));
        const bool ok = device && SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client));
        std::printf("%s=%s\n", key, ok ? "system" : "missing");
    }
    ComPtr<IMediaObject> canceller;
    const bool ok = SUCCEEDED(::CoCreateInstance(__uuidof(CWMAudioAEC), nullptr, CLSCTX_INPROC_SERVER,
                                                 IID_PPV_ARGS(&canceller)));
    std::printf("echo-cancel=%s\n", ok ? "system" : "missing");
    std::fflush(stdout);
    return 0;
}

bool writeAll(int fd, const void* data, size_t n) {
    const auto* p = static_cast<const char*>(data);
    while (n > 0) {
        const int w = ::_write(fd, p, static_cast<unsigned>(n));
        if (w <= 0) return false;
        p += w;
        n -= static_cast<size_t>(w);
    }
    return true;
}

}
