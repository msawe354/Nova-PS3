#pragma once
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace nova {
// Gather a complete file I/O range before transferring bytes or changing
// file position. Adjacent mapped regions need not be contiguous in RAM.
template<MemoryManager::Access access> class GuestSpan {
    static_assert(access==MemoryManager::Read || access==MemoryManager::Write);
    struct Part { uint32_t physical,size; };
    std::vector<Part> parts;
public:
    static bool valid(const Ppu& p,uint64_t addr,uint64_t bytes) {
        if(!addr || !bytes) return false;
        if(addr<0x30000000) return p.pages.allows(addr,bytes,access);
        try { GuestSpan checked(p,addr,bytes); return true; }
        catch(const std::out_of_range&) { return false; }
    }
    GuestSpan(const Ppu& p,uint64_t addr,uint64_t bytes) {
        if(!addr || addr>UINT32_MAX || bytes>0x100000000ull-addr)
            throw std::out_of_range("invalid guest buffer");
        while(bytes) {
            uint32_t length=uint32_t(std::min<uint64_t>(bytes,65536-(addr&65535)));
            uint32_t physical=uint32_t(addr);
            if(addr>=0x30000000) physical=p.vm.physical(addr,length,access==MemoryManager::Write);
            else p.pages.require(addr,length,access);
            if(uint64_t(physical)+length>p.memory.size()) throw std::out_of_range("invalid guest backing");
            if(!parts.empty() && uint64_t(parts.back().physical)+parts.back().size==physical)
                parts.back().size+=length;
            else parts.push_back({physical,length});
            addr+=length;
            bytes-=length;
        }
    }
    template<class Fn> void read(const Ppu& p,Fn consume) const requires (access==MemoryManager::Read) {
        for(auto [physical,size]:parts) consume(std::span(p.memory).subspan(physical,size));
    }
    template<class Fn> bool write(Ppu& p,Fn produce) const requires (access==MemoryManager::Write) {
        for(auto [physical,size]:parts) {
            p.reservations.invalidate(physical,size);
            if(!produce(std::span(p.memory).subspan(physical,size))) return false;
        }
        return true;
    }
};
}
