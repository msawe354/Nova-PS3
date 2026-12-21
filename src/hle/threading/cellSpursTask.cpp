#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
namespace nova {
namespace {
constexpr uint32_t invalid=0x80410902,alignment=0x80410910,nullptr_error=0x80410911;
uint32_t initialize_barrier(Ppu& p) {
    const auto set=p.gpr[3],barrier=p.gpr[4],count=p.gpr[5];
    if(!set || !barrier) return nullptr_error;
    if((set|barrier)&127) return alignment;
    if(set>UINT32_MAX || barrier>UINT32_MAX || !count || count>128) return invalid;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler) return 0x8041090f;
    bool found=false;
    for(auto& [base,group]:scheduler->groups) {
        if((barrier>=base && barrier<base+4096ull) || group.tasksets.contains(barrier) ||
           group.queues.contains(barrier) || group.events.contains(barrier)) return invalid;
        if(auto owner=group.tasksets.find(set);owner!=group.tasksets.end()) {
            if(owner->second.shutdown) return 0x8041090f;
            found=true;
        }
    }
    if(!found) return invalid;
    // Experimental shared BE header. SPU atomic DMA must see the same
    // counters as the PPU. Keep waiter bitmaps in the reservation line.
    auto dst=p.translate(barrier,128,MemoryManager::Write);
    std::fill_n(p.memory.data()+dst,128,0);
    p.store(barrier,(count<<16)|count);
    p.store(barrier+12,set);
    return 0;
}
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
// Legacy tasksets supply their argument and eight SPU priorities explicitly.
uint32_t legacy_attr(Ppu& p) {
    const auto& r=p.gpr;
    if(!r[3] || !r[7]) return nullptr_error;
    if(r[3]&7) return alignment;
    if(r[4]!=1 || !r[8] || r[8]>8) return invalid;
    std::array<uint8_t,8> priority;
    auto src=p.translate(r[7],priority.size(),MemoryManager::Read);
    std::copy_n(p.memory.data()+src,priority.size(),priority.begin());
    if(std::ranges::any_of(priority,[](auto v){return v>15;})) return invalid;
    auto dst=p.translate(r[3],40,MemoryManager::Write);
    std::fill_n(p.memory.data()+dst,40,0);
    p.store(r[3],1);
    p.store(r[3]+4,r[5]);
    p.store(r[3]+8,r[6]>>32);
    p.store(r[3]+12,r[6]);
    std::copy(priority.begin(),priority.end(),p.memory.data()+dst+16);
    p.store(r[3]+24,r[8]);
    return 0;
}
bool taskset_name(Ppu& p,uint64_t ptr,std::string& name) {
    if(!ptr || ptr>UINT32_MAX) return false;
    for(unsigned i=0;i<256;++i) {
        auto c=p.memory[p.translate(ptr+i,1,MemoryManager::Read)];
        if(!c) return true;
        name.push_back(char(c));
    }
    return false;
}
uint32_t set_name(Ppu& p) {
    auto attr=p.gpr[3],name=p.gpr[4];
    if(!attr || !name) return nullptr_error;
    if(attr&7) return alignment;
    std::string value;
    if(p.load(attr)!=1 || !taskset_name(p,name,value)) return invalid;
    p.store(attr+28,name);
    return 0;
}
uint32_t create(Ppu& p,uint32_t revision) {
    auto group=p.gpr[3],addr=p.gpr[4],attr=p.gpr[5];
    if(!group || !addr || !attr) return nullptr_error;
    if((addr&127) || (attr&7)) return alignment;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler || group>UINT32_MAX || !scheduler->groups.contains(group)) return invalid;
    auto& g=scheduler->groups.at(group);
    auto src=p.translate(attr,40,MemoryManager::Read);
    auto dst=p.translate(addr,128,MemoryManager::Write);
    if(p.load(attr)!=revision || g.tasksets.size()>=16) return invalid;
    for(auto& [base,owner]:scheduler->groups) {
        if((addr>=base && addr<base+4096ull) || owner.tasksets.contains(addr)) return invalid;
    }
    SpursScheduler::Group::Taskset ts;
    if(revision && p.load(attr+28) && !taskset_name(p,p.load(attr+28),ts.name)) return invalid;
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
    if(nid==0x7fdf4fef) return [](Ppu& p){p.gpr[3]=initialize_barrier(p);};
    extern HostCall task_execution_function(uint32_t);
    if(auto fn=task_execution_function(nid)) return fn;
    if(nid==0x1ebcf459) return [](Ppu& p){
        auto& s=p.sysutil.scheduler;
        if(s && p.gpr[3]<=UINT32_MAX) for(auto& [addr,g]:s->groups) {
            if(!g.tasksets.contains(p.gpr[3])) continue;
            if(!g.tasksets.at(p.gpr[3]).tasks.empty()) {p.gpr[3]=0x8041090a;return;}
            if(std::ranges::any_of(g.workers,[](auto& w){return w.running;})) {
                p.gpr[3]=0x8041090a;
                return;
            }
            for(const auto& [key,flag]:g.events)
                if(flag.taskset==p.gpr[3] && flag.attached) {p.gpr[3]=0x8041090a;return;}
            for(const auto& [key,q]:g.queues)
                if(q.taskset==p.gpr[3] && (q.attached || !q.waiters.empty())) {p.gpr[3]=0x8041090a;return;}
            std::erase_if(g.queues,[&](const auto& item){return item.second.taskset==p.gpr[3];});
            std::erase_if(g.events,[&](const auto& item){return item.second.taskset==p.gpr[3];});
            g.tasksets.erase(p.gpr[3]);
            p.gpr[3]=0;
            return;
        }
        p.gpr[3]=invalid;
    };
    if(nid==0xc2acdf43) return [](Ppu& p){p.gpr[3]=init_attr(p);};
    if(nid==0x4a6465e3) return [](Ppu& p){p.gpr[3]=create(p,0);};
    if(nid==0x16394a4e) return [](Ppu& p){p.gpr[3]=legacy_attr(p);};
    if(nid==0x652b70e2) return [](Ppu& p){p.gpr[3]=set_name(p);};
    if(nid==0xc10931cb) return [](Ppu& p){p.gpr[3]=create(p,1);};
    return nullptr;
}
}
