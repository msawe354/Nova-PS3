#include "kernel/LV2Kernel.hpp"
namespace nova {
namespace {
constexpr uint32_t invalid=0x80010002,nomem=0x80010004,missing=0x80010005,busy=0x8001000a,
                   fault=0x8001000d,alignment_error=0x80010010;

bool output_word(const Ppu& cpu,uint64_t out) {
    if(!out) return false;
    try { cpu.backing(out,4,MemoryManager::Write); return true; }
    catch(const std::out_of_range&) { return false; }
}

// Start must identify a reserved area, not an arbitrary address in it.
// Map the existing object's backing, not a fresh RAM allocation.
uint32_t search_and_map(Ppu& cpu) {
    const auto& r=cpu.gpr;
    const uint64_t base=r[3],id=r[4],flags=r[5],out=r[6];
    if(base>UINT32_MAX || id>UINT32_MAX || (flags!=0 && flags!=0x40000 && flags!=0x80000)) return invalid;
    auto& vm=cpu.vm;
    const auto region=vm.reservations.find(uint32_t(base));
    if(region==vm.reservations.end()) return invalid;
    auto object=vm.objects.find(uint32_t(id));
    if(object==vm.objects.end()) return missing;
    auto& memory=object->second;
    if(memory.page<region->second.page) return alignment_error;
    if(memory.mapped) return busy; // existing single-view mapper object model
    if(!output_word(cpu,out)) return fault;

    const uint64_t end=base+region->second.bytes;
    auto align=[&](uint64_t n) {return (n+memory.page-1)&~(uint64_t(memory.page)-1);};
    uint64_t candidate=align(base);
    for(auto it=vm.mappings.lower_bound(uint32_t(base));it!=vm.mappings.end() && it->first<end;++it) {
        const uint64_t occupied=it->first;
        if(candidate<=occupied && memory.bytes<=occupied-candidate) break;
        candidate=std::max(candidate,align(occupied+vm.objects.at(it->second).bytes));
    }
    if(candidate>=end || memory.bytes>end-candidate) return nomem;
    const auto address=uint32_t(candidate);
    if(!vm.mappings.emplace(address,uint32_t(id)).second) return busy;
    memory.mapped=address;
    memory.read_only=flags==0x80000;
    cpu.store(out,address); // already validated; no guest thread runs during this call
    return 0;
}
}
uint32_t Lv2::mapper_call(Ppu& cpu) {
    if(cpu.gpr[11]==337) return search_and_map(cpu);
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
    if(!output_word(cpu,out)) return fault;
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
