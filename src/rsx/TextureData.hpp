#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace nova::rsx {
class TexturePixels final {
    const std::vector<uint8_t> pixels_;
public:
    explicit TexturePixels(std::vector<uint8_t> owned):pixels_(std::move(owned)) {}
    std::span<const uint8_t> bytes() const {return pixels_;}
};
struct TextureMemo {
    uint32_t width{},height{},format{},remap{};
    std::vector<uint8_t> source; // Only visible texel bytes, tightly packed in guest order.
    std::shared_ptr<const TexturePixels> decoded;
};
struct TextureWork {
    uint64_t decoded{},uploads{},uploaded_bytes{};
};
}
