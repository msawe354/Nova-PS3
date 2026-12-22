#pragma once
#include "media/Mpeg2AccessUnits.hpp"
#include <functional>
#include <memory>

namespace nova::media {
// Native host-side decoding only. Samples are owned, in display order, Y then
// U then V with no row padding. Chroma dimensions round up in each direction.
struct Yuv420Picture {
    int width, height;
    std::optional<uint64_t> pts; // Raw PES presentation time in 90 kHz ticks, if supplied.
    std::vector<uint8_t> samples;
    bool full_range{}; // MPEG YUV defaults to studio range unless explicitly full-range.
    std::optional<uint64_t> user_data; // Exact input tag for this picture, never inferred from output order.
};
class Mpeg2Decoder {
public:
    using Output = std::function<void(Yuv420Picture)>;
    explicit Mpeg2Decoder(Output output);
    ~Mpeg2Decoder();
    // Input in decoding order. Output runs synchronously; do not re-enter.
    // Discard the decoder after any error. Each call may produce 0..N pictures.
    static bool supports_user_data() noexcept;
    void push(const Mpeg2AccessUnit& unit, std::optional<uint64_t> user_data = {});
    void finish(); // Drain delayed pictures, then close the sequence.
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
