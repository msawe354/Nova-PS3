#pragma once
#include "cpu/ppu/PPU.hpp"
#include <stdexcept>

namespace nova::rsx {
struct State { unsigned color{}; };
inline unsigned color_mask(unsigned bits) {
    if(!bits || bits&~0xf0u) throw std::runtime_error("unsupported RSX mask");
    return ((bits&16)?0xff0000u:0) | ((bits&32)?0xff00u:0) |
           ((bits&64)?0xffu:0) | ((bits&128)?0xff000000u:0);
}
// Method packets on subchannel 0. The caller owns GET/PUT and persistent state.
template<class Clear>
void drain(const Ppu& cpu, unsigned get, unsigned put, State& state, Clear clear) {
    if((get|put)&3 || get>put || put>cpu.memory.size())
        throw std::runtime_error("bad FIFO range");
    while(get<put) {
        const auto packet=cpu.load(get);
        get+=4;
        if(!packet) continue;
        if(packet&~0x5ffc1ffcu) throw std::runtime_error("unsupported FIFO header");
        auto stride=(packet&0x40000000u)?0u:4u;
        unsigned count=(packet>>18)&2047;
        unsigned method=packet&0x1ffc;
        if(!count || count>(put-get)/4) throw std::runtime_error("truncated FIFO");
        for(unsigned i=0;i<count;i++,method+=stride,get+=4) {
            unsigned value=cpu.load(get);
            if(method==0x1d90) state.color=value;
            else if(method==0x1d94) clear(state.color,color_mask(value));
            else throw std::runtime_error("unsupported RSX method or mask");
        }
    }
}
template<class Clear>
void drain(const Ppu& cpu,unsigned get,unsigned put,Clear clear) {
    State state;
    drain(cpu,get,put,state,[&](unsigned color,unsigned mask){
        if(mask!=0xffffffffu) throw std::runtime_error("partial clear requires mask support");
        clear(color);
    });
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
