#pragma once
#include "media/Mpeg2Decoder.hpp"

namespace nova { struct Ppu; }
namespace nova::media {
// Wire-format helpers only, not registered guest exports. Input is owned;
// a future asynchronous adapter must not retain a guest pointer to the bytes.
struct VdecGuestAu {
    Mpeg2AccessUnit unit;
    uint64_t user_data;
};
VdecGuestAu read_vdec_au(const Ppu& p, uint64_t descriptor);
// Format 3 (native planar YUV420). Gather the entire destination before writing.
void write_vdec_picture(Ppu& p, uint64_t format, uint64_t buffer, const Yuv420Picture& pic);
}
