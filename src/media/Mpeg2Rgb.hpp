#pragma once
#include "media/VideoDecoder.hpp"
namespace nova::media {
// This does not change resolution or perform HDR transfer conversion.
// Caller has already checked tightly packed 8-bit YUV420p buffer dimensions.
enum class PackedVideoFormat { Argb, Rgba, Uyvy };
std::vector<uint8_t> pack_vdec_picture(const Yuv420Picture&, PackedVideoFormat, bool bt709, uint8_t alpha);
}
