#pragma once
#include "cpu/ppu/PPU.hpp"
#include <stdexcept>

namespace nova::rsx {
// Incrementing method packets on subchannel 0. The caller owns GET/PUT.
template<class Clear>
void drain(const Ppu& cpu, unsigned get, unsigned put, Clear clear) {
    if((get|put)&3 || get>put || put>cpu.memory.size())
        throw std::runtime_error("bad FIFO range");
    unsigned color=0;
    while(get<put) {
        const auto packet=cpu.load(get);
        get+=4;
        if(!packet) continue;
        if(packet&~0x1ffc1ffcu) throw std::runtime_error("unsupported FIFO header");
        unsigned count=(packet>>18)&2047;
        unsigned method=packet&0x1ffc;
        if(!count || count>(put-get)/4) throw std::runtime_error("truncated FIFO");
        for(unsigned i=0;i<count;i++,method+=4,get+=4) {
            unsigned value=cpu.load(get);
            if(method==0x1d90) color=value;
            else if(method==0x1d94 && value==0xf0) clear(color);
            else throw std::runtime_error("unsupported RSX method or mask");
        }
    }
}

// Guest code emits a two-method packet in big-endian main memory.
inline Ppu clear_program() {
    Ppu cpu(256);
    unsigned pc=0;
    for(auto op:{0x3c600008u,0x60631d90u,0x90600080u,
                 0x3c80ff28u,0x60845ac0u,0x90800084u,
                 0x38a000f0u,0x90a00088u}) {
        cpu.store(pc,op);
        pc+=4;
    }
    while(cpu.pc<pc) cpu.step();
    return cpu;
}
}
