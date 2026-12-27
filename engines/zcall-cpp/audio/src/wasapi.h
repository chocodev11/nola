// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace zcall::audio {

class VolumeControl;

using MaybeName = std::optional<std::string>;

MaybeName present(const MaybeName& name, const std::string& kind);
MaybeName fallbackMicSource(const MaybeName& chosen);
std::shared_ptr<VolumeControl> endpointVolumeControl();
std::string volumeText(float scalar);
float volumeScalar(int64_t raw);
void joinProAudio();
std::string rtSummary();
int checkDeps();

}
