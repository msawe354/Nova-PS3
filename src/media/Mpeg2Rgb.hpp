#pragma once
#include "media/VideoDecoder.hpp"
namespace nova::media {
// This does not change resolution or perform HDR transfer conversion.
// Caller has already checked tightly packed 8-bit YUV420p buffer dimensions.
std::vector<uint8_t> mpeg2_rgb(const Yuv420Picture&, bool rgba, bool bt709, uint8_t alpha);
}
