#pragma once
#include "media/MpegProgramStream.hpp"
#include <array>

namespace nova::media {
// Stereo 48 kHz s16 PAMF only. A private PES can end in the middle of a
// sample. Return whole little-endian interleaved stereo frames, not audio AUs.
class PamfLpcm {
public:
    PamfLpcm(MpegProgramStream& stream,uint8_t private_id);
    std::optional<std::vector<uint8_t>> next(); // discard reader after errors
private:
    MpegProgramStream& stream_;
    uint8_t id_;
    std::array<uint8_t,4> tail_{};
    size_t count_{};
};
}
