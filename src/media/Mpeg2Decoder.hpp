#pragma once
#include "media/Mpeg2AccessUnits.hpp"
#include "media/VideoDecoder.hpp"
#include <utility>

namespace nova::media {
// Existing program-stream callers select the MPEG-2 codec explicitly here.
class Mpeg2Decoder final : public VideoDecoder {
public:
    explicit Mpeg2Decoder(Output output) : VideoDecoder(VideoCodec::Mpeg2, std::move(output)) {}
};
}
