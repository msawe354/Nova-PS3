#include "kernel/LV2Kernel.hpp"
#include <algorithm>

namespace nova {
uint32_t Lv2::memory_call(Ppu& cpu) {
    constexpr uint32_t invalid=0x80010002, no_memory=0x80010004;
    constexpr uint32_t fault=0x8001000d, alignment_error=0x80010010;
    const auto& r=cpu.gpr;
    if(r[11]==349) return cpu.pages.release(r[3],MemoryManager::Owner::Guest)?0:invalid;
    auto bytes=r[3],flags=r[4],out=r[5];
    unsigned alignment=flags==0x200?65536:flags==0x400?1048576:0;
    if(!alignment || !bytes) return invalid;
    if(bytes%alignment) return alignment_error;
    if(!out || !cpu.pages.allows(out,4,MemoryManager::Write)) return fault;
    auto addr=cpu.pages.allocate(bytes,alignment,MemoryManager::Owner::Guest);
    if(!addr) return no_memory;
    std::fill_n(cpu.memory.data()+addr,bytes,0);
    cpu.store(out,addr);
    return 0;
}
}
