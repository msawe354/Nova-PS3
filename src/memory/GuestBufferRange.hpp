#pragma once
#include "cpu/ppu/PPU.hpp"

namespace nova {
// Check ordinary guest RAM/VM, not MMIO, without performing a read, write
// or reservation invalidation. A later successful store still invalidates.
inline bool guest_buffer_range(const Ppu& p,uint64_t ptr,uint64_t size,MemoryManager::Access access){
    if(!ptr || ptr>=0xe0000000ull || size>0xe0000000ull-ptr)return false;
    try{
        if(ptr>=0x30000000){p.vm.physical(ptr,size,access==MemoryManager::Write);return true;}
        return p.pages.allows(ptr,size,access);
    }catch(const std::out_of_range&){return false;}
}
}
