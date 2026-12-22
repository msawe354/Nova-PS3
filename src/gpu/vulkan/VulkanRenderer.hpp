#pragma once
#include "rsx/shaders/ShaderProgram.hpp"
namespace nova::rsx {
struct Texture {
    uint32_t width{},height{},s{},t{},min{},mag{};
    // With no snapshot, direct callers upload their mutable pixels on every draw.
    std::vector<uint8_t> rgba;
    std::shared_ptr<const TexturePixels> snapshot;
    std::optional<TextureDelta> delta;
    std::span<const uint8_t> pixels() const {
        return snapshot?snapshot->bytes():std::span<const uint8_t>(rgba);
    }
};
struct Frame {
    uint32_t width{},height{},x{},y{},w{},h{},mode{},mask{};
    bool blend{};
    uint32_t src{},dst{},equation{};
    // A whole target or just the tightly packed scissor rectangle. Both
    // contain input color for blending and receive the completed draw.
    std::vector<uint8_t> rgba;
    // Tightly packed scissor, low 24 bits of each native uint32_t.
    std::vector<uint32_t> depth;
    uint32_t depth_func{};
    bool depth_write{};
    struct Stencil {
        uint32_t func,ref,read_mask,write_mask,fail,depth_fail,pass;
    };
    std::optional<Stencil> stencil;
    std::vector<uint8_t> stencil_values;
    uint32_t alpha_reference{};
};
size_t draw_vulkan(const Pipeline&,std::span<const Context::InlineVertex>,const Texture&,Frame&);
#ifdef _WIN32
void present_vulkan(std::span<const uint8_t>,unsigned width,unsigned height);
#endif
}
