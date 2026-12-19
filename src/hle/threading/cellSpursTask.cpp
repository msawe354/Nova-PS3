#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
namespace nova {
namespace {
constexpr uint32_t invalid=0x80410902,alignment=0x80410910,nullptr_error=0x80410911;
// Experimental prefix for revision zero. Keep guest pointers and counters big endian.
uint32_t init_attr(Ppu& p) {
    auto addr=p.gpr[3];
    if(!addr) return nullptr_error;
    if(addr&7) return alignment;
    if(p.gpr[4]) return invalid;
    auto dst=p.translate(addr,40,MemoryManager::Write);
    std::fill_n(p.memory.data()+dst,40,0);
    std::fill_n(p.memory.data()+dst+16,8,1);
    p.store(addr+24,8);
    return 0;
}
uint32_t create(Ppu& p) {
    auto group=p.gpr[3],addr=p.gpr[4],attr=p.gpr[5];
    if(!group || !addr || !attr) return nullptr_error;
    if((addr&127) || (attr&7)) return alignment;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler || group>UINT32_MAX || !scheduler->groups.contains(group)) return invalid;
    auto& g=scheduler->groups.at(group);
    auto src=p.translate(attr,40,MemoryManager::Read);
    auto dst=p.translate(addr,128,MemoryManager::Write);
    if(p.load(attr) || g.tasksets.size()>=16) return invalid;
    for(auto& [base,owner]:scheduler->groups) {
        if((addr>=base && addr<base+4096ull) || owner.tasksets.contains(addr)) return invalid;
    }
    SpursScheduler::Group::Taskset ts;
    ts.argument=(uint64_t(p.load(attr+8))<<32)|p.load(attr+12);
    std::copy_n(p.memory.data()+src+16,8,ts.priorities.begin());
    ts.contention=p.load(attr+24);
    if(!ts.contention || ts.contention>8 ||
       std::ranges::any_of(ts.priorities,[](auto v){return v>15;})) return invalid;
    g.tasksets.emplace(addr,ts);
    std::fill_n(p.memory.data()+dst,128,0);
    return 0;
}
}
HostCall taskset_function(uint32_t nid) {
    if(nid==0x1ebcf459) return [](Ppu& p){
        auto& s=p.sysutil.scheduler;
        if(s && p.gpr[3]<=UINT32_MAX) for(auto& [addr,g]:s->groups) {
            if(!g.tasksets.contains(p.gpr[3])) continue;
            if(std::ranges::any_of(g.workers,[](auto& w){return w.running;})) {
                p.gpr[3]=0x8041090a;
                return;
            }
            g.tasksets.erase(p.gpr[3]);
            p.gpr[3]=0;
            return;
        }
        p.gpr[3]=invalid;
    };
    if(nid==0xc2acdf43) return [](Ppu& p){p.gpr[3]=init_attr(p);};
    if(nid==0x4a6465e3) return [](Ppu& p){p.gpr[3]=create(p);};
    return nullptr;
}
}
