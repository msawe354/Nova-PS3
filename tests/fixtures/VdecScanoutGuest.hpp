#pragma once
#include "loader/elf/ELFLoader.hpp"
#include "rsx/RSXContext.hpp"
#include <span>

namespace vdec_test {
// A small, original BE PPC64 ELF: copy r3 to guest local framebuffer r4,
// append the hardware flip method and display ID to the FIFO, publish PUT.
// The harness supplies a preconfigured context, not a cellVdec HLE import.
inline constexpr uint32_t entry=0x70000, fifo=0x49000, returned=0x72000, seg=65536;
inline nova::Ppu load_guest() {
    constexpr uint32_t words[]={0x81430000,0x91440000,0x38630004,0x38840004,0x4200fff0,
                                0x90c50000,0x90e50004,0x91090000,0x4e800020};
    nova::Ppu image(128+sizeof(words));
    image.store(0,0x7f454c46);image.store(4,0x02020100);image.store(16,0x00020015);
    image.store(20,1);image.store(28,entry);image.store(36,64);image.store(52,0x00400038);
    image.store(56,0x00010000);image.store(64,1);image.store(68,5);image.store(76,128);
    image.store(84,entry);image.store(100,sizeof(words));image.store(108,sizeof(words));
    for(unsigned i=0;i<std::size(words);++i) image.store(128+i*4,words[i]);
    auto p=nova::load_elf(image.memory);
    p.pages.map(4*seg,seg,nova::MemoryManager::Read|nova::MemoryManager::Write);
    auto ctx=std::make_shared<nova::rsx::Context>();
    p.sysutil.gcm.context=ctx;
    if(!p.sysutil.gcm.insert(0,nova::rsx::IoMap::page,0))
        throw std::runtime_error("scanout guest: cannot map FIFO");
    p.vm.objects[5]={6*seg,seg,seg,nova::rsx::Context::local};
    p.vm.mappings[nova::rsx::Context::local]=5;
    ctx->base=0x46000;ctx->flip_mode=1;
    p.store(ctx->control(),fifo);p.store(ctx->control()+4,fifo);
    return p;
}
inline void submit(nova::Ppu& p,uint32_t guest_argb,uint32_t w,uint32_t h,
                   uint32_t index,std::span<const uint8_t> reference) {
    auto& ctx=*p.sysutil.gcm.context;
    const uint32_t id=index%2, offset=id*32768, at=fifo+index*8;
    if(!w || !h || uint64_t(w)*h*4>32768 || reference.size()!=uint64_t(w)*h*4)
        throw std::runtime_error("scanout fixture size");
    ctx.buffers[id]={offset,w*4,w,h};
    p.pc=entry;p.lr=returned;p.ctr=w*h;
    p.gpr[3]=guest_argb;p.gpr[4]=nova::rsx::Context::local+offset;
    p.gpr[5]=at;p.gpr[6]=0x0004e920;p.gpr[7]=id;p.gpr[8]=at+8;p.gpr[9]=ctx.control();
    for(unsigned n=0;p.pc!=returned && n<w*h*5+10;++n) p.step();
    if(p.pc!=returned || p.load(ctx.control())!=at+8 || p.load(ctx.control()+4)!=at)
        throw std::runtime_error("guest did not publish the flip");
    nova::rsx::service_display(p,1+index);
    if(ctx.front!=id || ctx.has_draw || ctx.draw_since_flip || p.load(ctx.control()+4)!=at+8 ||
       !std::ranges::equal(ctx.scanout,reference))
        throw std::runtime_error("actual RSX scanout disagrees with decoded guest ARGB");
}
}
