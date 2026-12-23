#pragma once
#include "cpu/ppu/PPU.hpp"
#include <optional>

namespace nova {
struct GuestFunctionEntry {uint32_t entry,toc;};
// Resolve only the compact ABI, or a still-intact loader-indexed record
// from a recognized plain PSL1GHT ELF. Never modify guest bytes.
inline std::optional<GuestFunctionEntry> guest_function_entry(const Ppu& p,uint64_t ptr) {
    if(!ptr || (ptr&3) || ptr>UINT32_MAX-7) return {};
    try {
        auto word=[&](uint64_t at){return p.read_word(at,MemoryManager::Read);};
        const auto entry=word(ptr),toc=word(ptr+4);
        if(entry && !(entry&3) && p.can_fetch(entry))return GuestFunctionEntry{entry,toc};
        if(entry || toc)return {}; // never repair a malformed compact descriptor
        auto it=p.plain_opd.find(uint32_t(ptr));
        if(it==p.plain_opd.end())return {};
        const auto& original=it->second;
        const uint64_t at=original.address;
        // Check all six words at use time. Neither an arbitrary preceding
        // address nor a guest rewrite acquires loader-proven provenance.
        if(word(at) || word(at+4)!=original.entry || word(at+8) ||
           word(at+12)!=original.toc || !p.can_fetch(original.entry))return {};
        return GuestFunctionEntry{original.entry,original.toc};
    } catch(const std::out_of_range&) {return {};}
}
}
