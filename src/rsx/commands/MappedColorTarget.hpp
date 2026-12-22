#pragma once
#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"

namespace nova::rsx {
// A linear ARGB8 color attachment in ordinary PPU RAM through RSX IO.
// Build the whole visible span list before a draw/clear can write any part.
// Never assume the next IO page has physically adjacent backing.
struct MappedColorTarget {
    struct Part {uint32_t ea,packed,bytes;};
    std::vector<Part> parts;
    MappedColorTarget(const Ppu& p,const Context& ctx,uint32_t offset,uint32_t pitch,
                      unsigned x,unsigned y,unsigned w,unsigned h) {
        const uint64_t start=offset+uint64_t(y)*pitch+4u*x;
        const uint64_t end=offset+uint64_t(y+h-1)*pitch+4u*(x+w);
        if(!w || !h || w>4096 || h>4096 || ((offset|pitch)&3) || pitch<4*(x+w) || end>IoMap::limit)
            throw std::runtime_error("invalid mapped GCM color bounds");
        for(const auto& t:ctx.tiles)
            if(t && t->bound && t->location==1 && t->offset<end && start<uint64_t(t->offset)+t->size)
                throw std::runtime_error("unsupported tiled mapped GCM color");
        parts.reserve(h);
        for(unsigned row=0;row<h;++row) {
            uint32_t io=static_cast<uint32_t>(start+uint64_t(row)*pitch);
            for(unsigned done=0;done<4*w;) {
                const auto n=std::min(4*w-done,4096-(io&4095));
                const auto ea=p.sysutil.gcm.translate(io,true);
                if(!ea || *ea>=0x30000000 || !p.pages.allows(*ea,n,MemoryManager::Read) ||
                   !p.pages.allows(*ea,n,MemoryManager::Write))
                    throw std::runtime_error("invalid mapped GCM color page or permissions");
                parts.push_back({*ea,4*w*row+done,n});
                done+=n;io+=n;
            }
        }
    }
    // A different DMA object or offset does not guarantee different storage:
    // main RAM may map the same physical bytes that back local video memory.
    // Compare actual visible row spans, not their pitch-filled bounding boxes.
    void check_depth(const Ppu& p,const DepthSurface& z,unsigned x,unsigned y,
                     unsigned w,unsigned h,bool writable) const {
        const unsigned bytes=4*w;
        std::vector<uint32_t> rows;
        rows.reserve(h);
        for(unsigned i=0;i<h;++i) {
            const auto ea=uint64_t(Context::local)+z.offset+uint64_t(y+i)*z.pitch+4*x;
            const auto phys=p.vm.physical(ea,bytes,writable);
            if(uint64_t(phys)+bytes>p.memory.size()) throw std::runtime_error("invalid GCM local depth backing");
            rows.push_back(phys);
        }
        if(!std::is_sorted(rows.begin(),rows.end())) std::sort(rows.begin(),rows.end());
        for(const auto& part:parts) {
            const auto next=std::lower_bound(rows.begin(),rows.end(),part.ea+part.bytes);
            if(next!=rows.begin() && uint64_t(next[-1])+bytes>part.ea)
                throw std::runtime_error("unsupported GCM physically overlapping color and depth");
        }
    }
    template<class Fn> void read(const Ppu& p,Fn fn) const {
        for(const auto& part:parts) fn(p.memory.data()+part.ea,part.packed,part.bytes);
    }
    template<class Fn> void write(Ppu& p,Fn fn) const {
        for(const auto& part:parts) {
            // Preserve reservation invalidations on every actually written span.
            const auto phys=p.translate(part.ea,part.bytes,MemoryManager::Write);
            fn(p.memory.data()+phys,part.packed,part.bytes);
        }
    }
};
}
