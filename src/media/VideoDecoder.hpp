#pragma once
#include "media/VideoAccessUnit.hpp"
#include <functional>
#include <memory>

namespace nova::media {
// Native host-side decoding only. Samples are owned, in display order, Y then
// U then V with no row padding. Chroma dimensions round up in each direction.
struct SourceClocks { std::optional<uint64_t> pts,dts; };
struct Yuv420Picture {
    int width, height;
    std::optional<uint64_t> pts; // Raw PES presentation time in 90 kHz ticks, if supplied.
    std::vector<uint8_t> samples;
    bool full_range{}; // MPEG YUV defaults to studio range unless explicitly full-range.
    std::optional<uint64_t> user_data; // Exact input tag for this picture, never inferred from output order.
    std::optional<SourceClocks> source_clocks; // Original AU clocks, distinct from output timing; absent without backend association.
};
enum class VideoCodec { Mpeg2, AvcAnnexB };
// Expects complete picture AUs. AVC Annex B SPS/PPS may instead be submitted
// separately at sequence start, before the first picture.
// This API is not an avcC parser, a packet demuxer, or a guest HLE registration.
class VideoDecoder {
public:
    using Output = std::function<void(Yuv420Picture)>;
    VideoDecoder(VideoCodec codec, Output output);
    virtual ~VideoDecoder();
    // Input in decoding order. Output runs synchronously; do not re-enter.
    // Discard the decoder after any error. Each call may produce 0..N pictures.
    static bool available(VideoCodec) noexcept;
    static bool supports_user_data() noexcept;
    void push(const VideoAccessUnit& unit, std::optional<uint64_t> user_data = {});
    void finish(); // Drain delayed pictures, then close the sequence.
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
