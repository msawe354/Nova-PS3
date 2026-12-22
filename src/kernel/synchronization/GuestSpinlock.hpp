#pragma once
#include "cpu/ppu/PPU.hpp"

namespace nova::guest_spinlock {
// A PSL1GHT spinlock occupies exactly one guest s32. No host owner table:
// inline guest accesses and distinct virtual mappings see the same word.
constexpr uint32_t held=0xabadcafe;
inline void validate(Ppu& p,uint64_t addr,bool read) {
    if(!addr || (addr&3) || addr>=0xe0000000ull)
        throw std::out_of_range("invalid guest spinlock word");
    // Non-mutating access check for RAM, sparse ELF ranges and mapper aliases.
    // A rejected request/merely parked waiter must not invalidate reservations.
    p.backing(addr,4,MemoryManager::Write);
    if(read)p.backing(addr,4,MemoryManager::Read);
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
