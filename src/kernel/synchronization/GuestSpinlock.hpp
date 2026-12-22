#pragma once
#include "memory/GuestBufferRange.hpp"

namespace nova::guest_spinlock {
// A PSL1GHT spinlock occupies exactly one guest s32. No host owner table:
// inline guest accesses and distinct virtual mappings see the same word.
constexpr uint32_t held=0xabadcafe;
inline void validate(Ppu& p,uint64_t addr,bool read) {
    if((addr&3) || !guest_buffer_range(p,addr,4,MemoryManager::Write) ||
       (read && !guest_buffer_range(p,addr,4,MemoryManager::Read)))
        throw std::out_of_range("invalid guest spinlock word");
}
inline bool available(Ppu& p,uint64_t addr) {
    validate(p,addr,true);
    return !p.load(addr);
}
// The cooperative runtime never switches PPU/SPU mid-HLE or between the
// scheduler's readiness scan and the selected waiter's claim. Ppu::store
// also invalidates guest reservation tickets for this physical granule.
inline void claim(Ppu& p,uint64_t addr){p.store(addr,held);}
inline void clear(Ppu& p,uint64_t addr){validate(p,addr,false);p.store(addr,0);}
}
