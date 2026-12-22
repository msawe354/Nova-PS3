#pragma once
#include "media/MpegProgramStream.hpp"
#include "media/PamfExtent.hpp"
#include <array>
#include <stdexcept>

namespace nova::media {
// One group with a single video and optional LPCM stream; table order is
// preserved. Reading stops at the last track, before EP tables or padding.
struct PamfDirectory {
    struct Track { uint8_t type{},channel{}; std::array<uint8_t,32> info{}; }; // guest types: AVC=0, M2V=1, LPCM=3
    PamfExtent extent;
    uint32_t count{};
    std::array<Track,2> tracks{};
    size_t bytes_read() const {return 0x88+48*count;}
};
class PamfDirectoryError: public std::runtime_error {
public:
    uint32_t code;
    PamfDirectoryError(uint32_t c,const char* description):std::runtime_error(description),code(c) {}
};
PamfDirectory read_pamf_directory(MpegProgramStream::Read& source,uint64_t known_size);
}
