#pragma once
#include "media/VideoDecoder.hpp"

namespace nova { struct Ppu; }
namespace nova::media {
// Wire-format helpers only, not registered guest exports. Input is owned;
// a future asynchronous adapter must not retain a guest pointer to the bytes.
struct VdecGuestAu {
    VideoAccessUnit unit;
    uint64_t user_data;
};
VdecGuestAu read_vdec_au(const Ppu& p, uint64_t descriptor);
// Planar YUV420, packed UYVY422, ARGB32 or RGBA32. Gather the entire destination before writing.
void write_vdec_picture(Ppu& p, uint64_t format, uint64_t buffer, const Yuv420Picture& pic);
}
