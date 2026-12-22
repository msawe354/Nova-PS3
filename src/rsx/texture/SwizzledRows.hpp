#pragma once
#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include <algorithm>
#include <bit>
#include <cstring>

namespace nova::rsx {
// Single-level, power-of-two, two-dimensional ARGB8. Interleave the shared
// low coordinate bits (X before Y); the longer axis contributes the tail.
template<class Consumer>
bool visit_swizzled_argb(Ppu& p,unsigned location,unsigned address,unsigned width,
                         unsigned height,TextureRect region,Consumer&& consume) {
    const auto spread=[](unsigned v) {
        v=(v|(v<<8))&0x00ff00ffu;
        v=(v|(v<<4))&0x0f0f0f0fu;
        v=(v|(v<<2))&0x33333333u;
        return (v|(v<<1))&0x55555555u;
    };
    const unsigned shared=std::countr_zero(std::min(width,height)),mask=(1u<<shared)-1;
    const auto linear_tail=[&](unsigned coordinate) {return (coordinate>>shared)<<(2*shared);};
    std::vector<unsigned> xoffset(region.width);
    for(unsigned i=0;i<region.width;i++) {
        const auto x=region.x+i;
        xoffset[i]=spread(x&mask)|linear_tail(x);
    }
    // Translate at most the visible intersection with a 4KiB page, not the
    // full image or an assumed-contiguous IO mapping. The short-lived pointer
    // cache is not retained across draws or when guest execution resumes.
    const unsigned limit=address+4*width*height;
    unsigned page=~0u,begin=0;
    const uint8_t* src=nullptr;
    std::vector<uint8_t> row(region.width*4);
    for(unsigned y=region.y;y<region.y+region.height;++y) {
        const auto yoffset=(spread(y&mask)<<1)|linear_tail(y);
        for(unsigned i=0;i<region.width;++i) {
            const auto pos=address+4*(xoffset[i]|yoffset),next=pos&~4095u;
            if(next!=page) {
                page=next;begin=std::max(page,address);
                const auto length=std::min(page+4096,limit)-begin;
                auto ea=location==1?std::optional<uint32_t>(Context::local+begin):
                                    p.sysutil.gcm.translate(begin,true);
                if(!ea) throw std::runtime_error("unmapped GCM texture");
                src=p.memory.data()+p.translate(*ea,length,MemoryManager::Read);
            }
            std::memcpy(row.data()+4*i,src+(pos-begin),4);
        }
        if(!consume(row.data(),region.x,y,region.width*4)) return false;
    }
    return true;
}
}
