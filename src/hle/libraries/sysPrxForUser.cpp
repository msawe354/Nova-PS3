#include "hle/HLEModule.hpp"
#include <algorithm>
namespace nova {
void initialize_tls(Ppu& cpu) {
    auto& tls=cpu.tls;
    if(!tls.thread_pointer) {
        if(tls.size>cpu.memory.size() || tls.initialized>tls.size)
            throw std::runtime_error("invalid TLS size");
        if(tls.initialized) cpu.pages.require(tls.source,tls.initialized,MemoryManager::Read);
        uint64_t bytes=(std::max<uint64_t>(tls.size,0x7000)+0x100+65535)&~65535ULL;
        auto base=cpu.pages.allocate(bytes,65536);
        if(!base) throw std::runtime_error("no memory for TLS");
        auto area=cpu.memory.data()+base;
        std::fill_n(area,bytes,0);
        if(tls.initialized) std::copy_n(cpu.memory.data()+tls.source,tls.initialized,area+0x100);
        tls.thread_pointer=base+0x7100;
    }
    cpu.gpr[13]=tls.thread_pointer;
    cpu.gpr[3]=0;
}
}
