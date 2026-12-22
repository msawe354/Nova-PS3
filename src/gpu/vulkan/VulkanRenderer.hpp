#pragma once
#include "rsx/shaders/ShaderProgram.hpp"
#include "rsx/geometry/QuadElements.hpp"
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
    uint32_t src{},dst{},equation{},blend_constant{};
    // A whole target or just the tightly packed scissor rectangle. Both
    // contain input color for blending and receive the completed draw.
    std::vector<uint8_t> rgba;
    // Tightly packed scissor, low 24 bits of each native uint32_t.
    std::vector<uint32_t> depth;
    uint32_t depth_func{};
    bool depth_write{};
    struct Stencil {
        uint32_t func,ref,read_mask,write_mask,fail,depth_fail,pass;
        bool operator==(const Stencil&) const=default;
    };
    std::optional<Stencil> stencil,back_stencil;
    enum class Cull {None,Front,Back,Both};
    Cull cull{};
    bool clockwise_front{};
    bool writes_stencil() const {
        return (stencil && stencil->write_mask) || (back_stencil && back_stencil->write_mask);
    }
    std::vector<uint8_t> stencil_values;
    uint32_t alpha_reference{};
    std::vector<VertexRange> restarted;
};
struct DrawWork {size_t bytes{};unsigned count{},partial{},sets{},writes{},samplers{},command_setups{};};
DrawWork draw_vulkan_textures(PipelineView,std::span<const Context::InlineVertex>,
                                      std::span<const Texture>,Frame&);
inline size_t draw_vulkan(PipelineView p,std::span<const Context::InlineVertex> v,const Texture& t,Frame& f) {
    return draw_vulkan_textures(p,v,std::span(&t,p.fragment.textures?1u:0u),f).bytes;
}
#ifdef _WIN32
void present_vulkan(std::span<const uint8_t>,unsigned width,unsigned height);
#endif
}
