#include "kernel/LV2Kernel.hpp"
namespace nova {
uint32_t Lv2::mapper_call(Ppu& cpu) {
    constexpr uint32_t invalid=0x80010002,nomem=0x80010004,fault=0x8001000d;
    constexpr uint64_t granularity=0x10000000,limit=0xc0000000;
    auto& r=cpu.gpr;
    auto& reservations=cpu.vm.reservations;
    if(r[11]==331) {
        if(r[3]>UINT32_MAX) return invalid;
        auto it=reservations.find(uint32_t(r[3]));
        if(it==reservations.end()) return invalid;
        auto m=cpu.vm.mappings.lower_bound(it->first);
        if(m!=cpu.vm.mappings.end() && m->first<r[3]+it->second.bytes) return 0x8001000a;
        reservations.erase(it);
        return 0;
    }
    auto size=r[3],flags=r[4],alignment=r[5],out=r[6];
    // PSL1GHT sys/memory.h: PAGE_SIZE and ACCESS_RIGHT_ANY are
    // independent fields. Only unrestricted/default access is implemented;
    // do not accidentally treat a restriction or an unknown bit as ANY.
    const auto access=flags&0xf,page=flags&~uint64_t(0xf);
    if(!size || size%granularity || (access!=0 && access!=0xf) ||
       (page!=0x400 && page!=0x200)) return invalid;
    if(!alignment) alignment=granularity;
    if(alignment<granularity || alignment>0x80000000 || (alignment&(alignment-1))) return invalid;
    if(!out) return fault;
    try { cpu.backing(out,4,MemoryManager::Write); }
    catch(const std::out_of_range&) { return fault; }
    auto align=[&](uint64_t a){return (a+alignment-1)&~(alignment-1);};
    uint64_t candidate=align(std::max<uint64_t>(0x30000000,cpu.memory.size()));
    if(size>limit) return nomem;
    for(auto [base,region]:reservations) {
        if(candidate+size<=base) break;
        candidate=std::max(candidate,align(uint64_t(base)+region.bytes));
    }
    if(candidate>limit-size) return nomem;
    // Only reserve virtual space. Reads and writes still fault until backed.
    reservations.emplace(candidate,VirtualAddressSpace::Reservation{uint32_t(size),page==0x400?1048576u:65536u});
    cpu.store(out,uint32_t(candidate));
    return 0;
}
}
