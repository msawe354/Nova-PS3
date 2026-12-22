#pragma once
#include <cstdint>
#include <optional>
#include <vector>

namespace nova::media {
// One compressed picture AU in decoding order. Timestamps are raw 90 kHz
// stream values, not synthesized from display order.
struct VideoAccessUnit {
    std::optional<uint64_t> pts, dts;
    std::vector<uint8_t> bytes;
};
}
