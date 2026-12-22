#include "rsx/shaders/ShaderProgram.hpp"
#include <cstring>

namespace nova::rsx {
struct DrawShaderMemo {
    struct Vertex {
        VertexProgram input;
        std::array<uint32_t,8> viewport;
        Shader shader;
    };
    struct Fragment {
        std::vector<Quad> input;
        std::array<uint32_t,3> state;
        Shader shader;
    };
    std::shared_ptr<const Vertex> vp;
    std::shared_ptr<const Fragment> fp;
    PipelineView view() const {return {vp->shader,fp->shader};}
};
PipelineView shaders_for_draw(Ppu& p,Context& c) {
    // No address or invalidate hint proves coherence: reread the guest FP
    // instruction/inline-literal stream, including its termination, every time.
    auto words=fragment_code(p,c);
    const auto reg=[&](unsigned offset){return c.registers[offset/4];};
    const bool alpha=reg(0x304)!=0;
    const std::array<uint32_t,8> viewport{reg(0x200)>>16,reg(0x204)>>16,
        reg(0xa20),reg(0xa24),reg(0xa28),reg(0xa30),reg(0xa34),reg(0xa38)};
    // Mutable alpha reference is a push constant, not generated shader code.
    const std::array<uint32_t,3> state{reg(0x1d60)&0x40,alpha,alpha?reg(0x308):0};
    const auto& vp=c.vertex;
    const auto& old=c.shader_memo;
    const bool vs=old && old->vp->viewport==viewport && old->vp->input.start==vp.start &&
        old->vp->input.valid==vp.valid &&
        !std::memcmp(old->vp->input.code.data(),vp.code.data(),sizeof(vp.code)) &&
        !std::memcmp(old->vp->input.constants.data(),vp.constants.data(),sizeof(vp.constants));
    const bool fs=old && old->fp->state==state && old->fp->input==words;
    if(vs && fs) {++c.shader_cache_hits;return old->view();}
    auto vertex=vs?old->vp:std::make_shared<DrawShaderMemo::Vertex>(vp,viewport,translate_vertex(c));
    std::shared_ptr<const DrawShaderMemo::Fragment> fragment;
    if(fs) fragment=old->fp;
    else {
        auto shader=translate_fragment(c,words);
        fragment=std::make_shared<DrawShaderMemo::Fragment>(std::move(words),state,std::move(shader));
    }
    // Nothing is published until both stages and their interface are valid.
    PipelineView{vertex->shader,fragment->shader}.check_interface();
    c.shader_memo=std::make_shared<DrawShaderMemo>(std::move(vertex),std::move(fragment));
    ++c.shader_translations;c.vertex_translations+=!vs;c.fragment_translations+=!fs;
    return c.shader_memo->view();
}
}
