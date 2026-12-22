#pragma once
#include "spu/SPU.hpp"
namespace nova {
struct RawSpu final : Spu, MMIORegion {
    bool running{};
    U32 read(U32 offset) override {
        if(offset<ls.size()) return word(offset);
        switch(offset) {
        case 0x44004: {
            if(!outbox) throw std::runtime_error("SPU outbox empty");
            auto value=*outbox;
            outbox.reset();
            return value;
        }
        case 0x44014:
            return U32(outbox.has_value()) | (U32(4-inbox.size())<<8) |
                   (U32(interrupt.has_value())<<16);
        case 0x44024: return running?1:stopped?2|(stop_code<<16):0;
        case 0x44034: return pc;
        default: throw std::runtime_error("unsupported raw SPU register read");
        }
    }
    void write(U32 offset,U32 value) override {
        if(offset<ls.size()) {
            for(unsigned i=0;i<4;i++) ls[offset+i]=value>>(24-8*i);
            return;
        }
        switch(offset) {
        case 0x5400c: notify_signal(0,value);return;
        case 0x5c00c: notify_signal(1,value);return;
        case 0x4400c:
            if(!send(value)) throw std::runtime_error("SPU inbox full");
            return;
        case 0x4401c:
            if(value>1) throw std::runtime_error("invalid SPU run control");
            running=value!=0;
            if(running) stopped=false;
            return;
        case 0x44034:
            if(running || value&~0x3fffcu) throw std::runtime_error("invalid SPU next PC");
            pc=value;
            return;
        default: throw std::runtime_error("unsupported raw SPU register write");
        }
    }
    void tick(Ppu* cpu=nullptr) {
        if(!running) return;
        step(cpu);
        if(stopped) running=false;
    }
};
}
