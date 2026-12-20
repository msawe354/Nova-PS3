#include "cpu/ppu/PPU.hpp"
#include <iostream>

namespace nova {
uint32_t tty_write(Ppu& p) {
    auto channel=p.gpr[3],ptr=p.gpr[4],len=p.gpr[5],out=p.gpr[6];
    if(channel>=16 || len>UINT32_MAX) return 0x80010002;
    if(!out || (!ptr && len)) return 0x8001000d;
    try {
        p.translate(out,4,MemoryManager::Write);
        if(len) {
            auto start=p.translate(ptr,len,MemoryManager::Read);
            // Guest text must not inject terminal escape sequences.
            std::string line;
            line.reserve(std::min<uint64_t>(len,4096));
            for(uint32_t i=0;i<len;++i) {
                unsigned c=p.memory[start+i];
                line.push_back((c>=32 && c<127) || c=='\n' || c=='\t'?char(c):'?');
                if(line.size()==4096 || i+1==len) {
                    std::clog<<line;
                    line.clear();
                }
            }
        }
        p.store(out,len);
        return 0;
    } catch(const std::out_of_range&) {return 0x8001000d;}
}
}
