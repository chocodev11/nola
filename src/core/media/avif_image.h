#pragma once

#include <QByteArray>
#include <QImage>
#include <optional>

namespace Zalos::Core::Media {

inline constexpr int kAvifHeadBytes = 256;

bool isAvif(const QByteArray& head);
bool canEncodeAvif();
std::optional<QByteArray> encodeAvif(const QImage& image, int quality);

}
