#include "hle/HLEModule.hpp"
#include <algorithm>
namespace nova {
namespace {
constexpr uint32_t invalid=0x80010002,nomem=0x80010004,missing=0x80010005,
                   busy=0x8001000a,fault=0x8001000d;
uint32_t allocate(Ppu& p) {
    auto bytes=p.gpr[3],flags=p.gpr[4],out=p.gpr[5];
    uint32_t page=flags==0x400?1048576:flags==0x200?65536:0;
    if(!page || !bytes || bytes%page) return invalid;
    if(!out || !p.pages.allows(out,4,MemoryManager::Write)) return fault;
    auto base=p.pages.allocate(bytes,page,MemoryManager::Owner::Mapper);
    if(!base) return nomem;
    std::fill_n(p.memory.data()+base,bytes,0);
    auto& vm=p.vm;
    do { ++vm.serial; } while(!vm.serial || vm.objects.contains(vm.serial));
    vm.objects.emplace(vm.serial,VirtualAddressSpace::Object{base,uint32_t(bytes),page,0});
    p.store(out,vm.serial);
    return 0;
}
uint32_t map(Ppu& p) {
    auto addr=p.gpr[3],id=p.gpr[4],flags=p.gpr[5];
    auto& vm=p.vm;
    if(addr>UINT32_MAX || id>UINT32_MAX ||
       (flags!=0 && flags!=0x40000 && flags!=0x80000)) return invalid;
    auto obj=vm.objects.find(id);
    if(obj==vm.objects.end()) return missing;
    auto& o=obj->second;
    if(o.mapped) return busy;
    auto region=vm.reservations.upper_bound(addr);
    if(region==vm.reservations.begin()) return invalid;
    --region;
    if(addr%o.page || o.page!=region->second.page ||
       addr+o.bytes>uint64_t(region->first)+region->second.bytes) return invalid;
    auto next=vm.mappings.lower_bound(addr);
    if(next!=vm.mappings.end() && next->first<addr+o.bytes) return busy;
    if(next!=vm.mappings.begin()) {
        auto prev=std::prev(next);
        if(uint64_t(prev->first)+vm.objects.at(prev->second).bytes>addr) return busy;
    }
    vm.mappings.emplace(addr,id);
    o.mapped=addr;
    o.read_only=flags==0x80000;
    return 0;
}
uint32_t unmap(Ppu& p) {
    auto addr=p.gpr[3],out=p.gpr[4];
    auto& vm=p.vm;
    if(!out || !p.pages.allows(out,4,MemoryManager::Write)) return fault;
    auto it=vm.mappings.find(addr);
    if(addr>=0xc0000000 || it==vm.mappings.end()) return invalid;
    p.store(out,it->second);
    vm.objects.at(it->second).mapped=0;
    vm.mappings.erase(it);
    return 0;
}
uint32_t release(Ppu& p) {
    auto& vm=p.vm;
    auto it=vm.objects.find(p.gpr[3]);
    if(p.gpr[3]>UINT32_MAX || it==vm.objects.end()) return missing;
    if(it->second.mapped) return busy;
    if(!p.pages.release(it->second.backing,MemoryManager::Owner::Mapper)) return invalid;
    vm.objects.erase(it);
    return 0;
}
}
HostCall mapper_function(uint32_t id) {
    switch(id) {
    case 0xb257540b: return [](Ppu& p){p.gpr[3]=allocate(p);};
    case 0xdc578057: return [](Ppu& p){p.gpr[3]=map(p);};
    case 0x4643ba6e: return [](Ppu& p){p.gpr[3]=unmap(p);};
    case 0x409ad939: return [](Ppu& p){p.gpr[3]=release(p);};
    default: return nullptr;
    }
}
}
