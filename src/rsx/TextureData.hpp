#pragma once
#include <cstddef>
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
struct TextureRect {
    uint32_t x{},y{},width{},height{};
    size_t texels() const {return size_t(width)*height;}
    size_t bytes() const {return 4*texels();}
    bool inside(uint32_t w,uint32_t h) const {
        return width && height && x<w && y<h && width<=w-x && height<=h-y;
    }
};
struct TextureDelta {
    std::shared_ptr<const TexturePixels> previous;
    TextureRect rect;
};
struct TextureMemo {
    uint32_t width{},height{},format{},remap{};
    std::vector<uint8_t> source; // Only visible texel bytes, tightly packed in guest order.
    std::shared_ptr<const TexturePixels> decoded;
};
struct TextureWork {
    uint64_t decoded{},uploads{},partial_uploads{},uploaded_bytes{};
    uint64_t descriptor_sets{},descriptor_writes{},sampler_creations{};
};
}
