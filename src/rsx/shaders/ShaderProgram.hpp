#pragma once
#include "rsx/RSXContext.hpp"
#include <span>
namespace nova::rsx {
struct Shader {
    std::vector<uint32_t> words;
    unsigned inputs{},outputs{},textures{};
    bool uses_alpha_reference{};
};
struct Pipeline {
    Shader vertex,fragment;
};
using Quad=VertexProgram::Quad;
Pipeline translate(const Context&,std::span<const Quad> fragments);
std::vector<Quad> fragment_code(Ppu&,const Context&);
void draw_vertices(Ppu&,Context&);
}
