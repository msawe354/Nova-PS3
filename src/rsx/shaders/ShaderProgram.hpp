#pragma once
#include "rsx/RSXContext.hpp"
#include <span>
#include <stdexcept>
namespace nova::rsx {
struct Shader {
    std::vector<uint32_t> words;
    unsigned inputs{},outputs{},textures{};
    bool uses_alpha_reference{};
    // Physical binding -> logical guest unit, in order of first TEX.
    std::array<unsigned,Context::max_draw_textures> texture_units{};
};
struct PipelineView {
    const Shader& vertex;
    const Shader& fragment;
    void check_interface() const {
        if(fragment.inputs&~vertex.outputs) throw std::runtime_error("invalid GCM missing shader varying");
    }
};
struct Pipeline {
    Shader vertex,fragment;
    operator PipelineView() const {return {vertex,fragment};}
};
using Quad=VertexProgram::Quad;
Shader translate_vertex(const Context&);
Shader translate_fragment(const Context&,std::span<const Quad>);
Pipeline translate(const Context&,std::span<const Quad> fragments);
std::vector<Quad> fragment_code(Ppu&,const Context&);
// The returned stage references remain valid until this context replaces its one-entry cache.
PipelineView shaders_for_draw(Ppu&,Context&);
void draw_vertices(Ppu&,Context&);
}
