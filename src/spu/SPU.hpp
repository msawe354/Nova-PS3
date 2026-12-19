#pragma once
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace nova {
struct Spu {
    using U32 = std::uint32_t;
    using Quad = std::array<U32,4>;
    std::array<Quad,128> reg{};
    std::vector<std::uint8_t> ls = std::vector<std::uint8_t>(256*1024);
    U32 pc{};
    bool stopped{};

    // Synchronous subset of MFC transfers. Only full quadwords.
    enum class Dma { Get, Put };
    void transfer(Dma cmd, Ppu& cpu, U32 ea, U32 local, U32 size) {
        cpu.pages.require(ea,size,cmd==Dma::Get?MemoryManager::Read:MemoryManager::Write);
        std::span<std::uint8_t> ram(cpu.memory);
        if (!size || size>16384 || ((ea|local|size)&15) ||
            ea>ram.size() || size>ram.size()-ea ||
            local>ls.size() || size>ls.size()-local)
            throw std::out_of_range("invalid MFC transfer");
        auto host=ram.subspan(ea,size);
        auto block=std::span(ls).subspan(local,size);
        if(cmd==Dma::Get) std::ranges::copy(host,block.begin());
        else std::ranges::copy(block,host.begin());
    }

    U32 word(U32 addr) const {
        U32 w=0;
        for(unsigned j=0;j<4;++j) w=w*256+ls.at(addr+j);
        return w;
    }

    void step() {
        if(stopped) return;
        if(pc&3) throw std::runtime_error("unaligned SPU PC");
        const U32 op=word(pc);
        auto& dst=reg[op&127];
        const auto& src=reg[(op>>7)&127];
        const U32 imm=static_cast<std::int32_t>(op<<8)>>22;
        const U32 addr=(src[0]+imm*16)&0x3fff0;
        if((op>>14)==0) stopped=true; // STOP
        else if((op>>23)==0x81) dst.fill(static_cast<std::int16_t>(op>>7)); // IL
        else if((op>>24)==0x1c) { // AI
            for(unsigned i=0;i<4;++i) dst[i]=src[i]+imm;
        } else if((op>>24)==0x34) { // LQD
            for(unsigned i=0;i<4;++i) dst[i]=word(addr+i*4);
        } else if((op>>24)==0x24) { // STQD
            for(unsigned i=0;i<16;++i) ls[addr+i]=dst[i/4]>>(24-8*(i%4));
        } else throw std::runtime_error("unsupported SPU instruction");
        pc=(pc+4)&0x3fffc;
    }
};
}
