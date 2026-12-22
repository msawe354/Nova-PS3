#pragma once
#include "cpu/ppu/PPU.hpp"

namespace nova {
// Check ordinary guest RAM/VM, not MMIO, without performing a read, write
// or reservation invalidation. A later successful store still invalidates.
inline bool guest_buffer_range(const Ppu& p,uint64_t ptr,uint64_t size,MemoryManager::Access access){
    if(!ptr || ptr>=0xe0000000ull || size>0xe0000000ull-ptr)return false;
    try{
        const auto physical=p.backing(ptr,size,access);
        return physical<=p.memory.size() && size<=p.memory.size()-physical;
    }catch(const std::out_of_range&){return false;}
}
}
