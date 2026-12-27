// SPDX-License-Identifier: BSD-3-Clause
#include "clip_guard.h"
#include "log.h"
#include "wasapi_com.h"

#include <endpointvolume.h>

#include <algorithm>
#include <cmath>

namespace zcall::audio {

namespace {

ComPtr<IAudioEndpointVolume> endpointVolume(const std::string& source) {
    ComPtr<IAudioEndpointVolume> volume;
    const auto device = openDevice(source.empty() ? defaultDevice(eCapture) : source);
    if (device) device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &volume);
    return volume;
}

class EndpointVolume : public VolumeControl {
public:
    bool available() override { return true; }
    std::optional<std::string> getVolume(const std::string& source) override {
        const auto volume = endpointVolume(source);
        float scalar = 0;
        if (!volume || FAILED(volume->GetMasterVolumeLevelScalar(&scalar))) return std::nullopt;
        return volumeText(scalar);
    }
    void setVolume(const std::string& source, int64_t raw) override {
        const auto volume = endpointVolume(source);
        if (!volume || FAILED(volume->SetMasterVolumeLevelScalar(volumeScalar(raw), nullptr)))
            logLine("mic volume: cannot set the microphone level");
    }
};

}

std::string volumeText(float scalar) { return fmt("/ %.0f%% / %.2f dB", 100.0 * scalar, 60.0 * std::log10(scalar)); }

float volumeScalar(int64_t raw) { return std::clamp(static_cast<float>(raw) / 65536.0f, 0.0f, 1.0f); }

std::shared_ptr<VolumeControl> endpointVolumeControl() { return std::make_shared<EndpointVolume>(); }

}
