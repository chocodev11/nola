// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "wasapi.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

namespace zcall::audio {

using Microsoft::WRL::ComPtr;

inline constexpr WAVEFORMATEX kVoiceFormat{WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
inline constexpr int kSamplesPerMs = 16;

std::string defaultDevice(EDataFlow flow);
int deviceIndex(EDataFlow flow, const std::string& id);
ComPtr<IMMDevice> openDevice(const std::string& id);
std::string deviceName(const std::string& id);
HRESULT openStream(const std::string& id, int bufferMs, HANDLE event, ComPtr<IAudioClient>& client);
std::string errorText(HRESULT hr);

}
