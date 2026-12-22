#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <algorithm>

namespace nova {
namespace {
// NOVA's private representation of the opaque 512-byte attribute object.
constexpr uint32_t invalid=0x80410702, alignment=0x80410710, null_pointer=0x80410711;
constexpr uint32_t busy=0x8041070a,state=0x8041070f;
// Both public 4 KiB SPURS launch forms create the same registered workers.
// No guest scratch attribute is created by the direct five-argument ABI.
uint32_t create_group(Ppu& p,uint64_t addr,uint32_t count,uint32_t priority,
                      uint32_t ppu_priority,uint32_t exit_when_idle,std::string_view name={}) {
    if(!count || count>6 || priority>255 || ppu_priority>3071 || exit_when_idle>1) return invalid;
    auto& sys=p.sysutil;
    if(sys.scheduler) {
        if(sys.scheduler->groups.size()>=16) return busy;
        for(auto& [other,g]:sys.scheduler->groups)
            if(addr<other+4096ull && other<addr+4096) return busy;
    }
    if(sys.next_spu_id>UINT32_MAX-1-count) return busy;
    auto base=p.translate(addr,4096,MemoryManager::Write);
    SpursScheduler::Group g;
    g.address=uint32_t(addr);
    g.priority=priority;
    g.ppu_priority=ppu_priority;
    g.exit_when_idle=exit_when_idle!=0;
    g.name=name;
    g.workers.resize(count);
    auto next=sys.next_spu_id;
    g.id=++next;
    for(auto& w:g.workers) w.id=++next;
    if(!sys.scheduler) sys.scheduler=std::make_shared<SpursScheduler>();
    sys.scheduler->groups.emplace(g.address,std::move(g));
    sys.next_spu_id=next;
    std::fill_n(p.memory.data()+base,4096,0);
    p.store(addr+0x100,UINT32_MAX);
    return 0;
}
uint32_t initialize(Ppu& p,bool with_attribute) {
    const auto& r=p.gpr;
    const auto addr=r[3],attr=r[4];
    if(!p.sysutil.spurs) return state;
    if(!addr || (with_attribute && !attr)) return null_pointer;
    if((addr&127) || (with_attribute && (attr&7))) return alignment;
    if(!with_attribute)
        return create_group(p,addr,uint32_t(r[4]),uint32_t(r[5]),uint32_t(r[6]),uint8_t(r[7]));
    auto base=p.translate(addr,4096,MemoryManager::Write);
    auto src=p.translate(attr,512,MemoryManager::Read);
    if(base<src+512 && src<base+4096) return invalid;
    auto length=p.load(attr+40);
    if(length>15) return invalid;
    return create_group(p,addr,p.load(attr+8),p.load(attr+12),p.load(attr+16),p.load(attr+20),
                        {reinterpret_cast<const char*>(p.memory.data()+src+24),length});
}
template<unsigned Operation> void service(Ppu& p) {
    auto& scheduler=p.sysutil.scheduler;
    auto& r=p.gpr;
    if(!scheduler || r[3]>UINT32_MAX) {r[3]=state;return;}
    auto it=scheduler->groups.find(r[3]);
    if(it==scheduler->groups.end()) {r[3]=state;return;}
    auto& g=it->second;
    if constexpr(Operation==0) {
        if(g.busy()) {r[3]=busy;return;}
        scheduler->groups.erase(it);
        if(scheduler->groups.empty() && scheduler->direct.empty()) scheduler.reset();
    } else {
        if(!r[4]) {r[3]=null_pointer;return;}
        if constexpr(Operation==1) p.store(r[4],g.workers.size());
        if constexpr(Operation==2) p.store(r[4],g.id);
        if constexpr(Operation==4) {
            auto out=r[4];
            auto offset=p.translate(out,280,MemoryManager::Write);
            std::fill_n(p.memory.data()+offset,280,0);
            p.store(out,g.workers.size());
            p.store(out+4,g.priority);
            p.store(out+8,g.ppu_priority);
            p.memory[offset+12]=g.exit_when_idle;
            p.store(out+36,g.id);
            for(unsigned i=0;i<g.workers.size();i++) p.store(out+40+4*i,g.workers[i].id);
            std::copy(g.name.begin(),g.name.end(),p.memory.data()+offset+88);
            p.store(out+104,g.name.size());
        }
        if constexpr(Operation==3) {
            if(!r[5]) {r[3]=null_pointer;return;}
            unsigned n=std::min<unsigned>(p.load(r[5]),g.workers.size());
            p.translate(r[5],4,MemoryManager::Write);
            p.translate(r[4],4*n,MemoryManager::Write);
            for(unsigned i=0;i<n;i++) p.store(r[4]+i*4,g.workers[i].id);
            p.store(r[5],n);
        }
    }
    r[3]=0;
}
uint32_t attribute(Ppu& p,bool init) {
    auto& r=p.gpr;
    auto a=r[3];
    if(!a) return null_pointer;
    if(a&7) return alignment;
    p.pages.require(a,512,MemoryManager::Write);
    if(init) {
        // Internal ABI includes the revision and SDK before the public arguments.
        if(!r[6] || r[6]>6 || r[7]>255 || r[8]>3071 || r[9]>1) return invalid;
        std::fill_n(p.memory.data()+a,512,0);
        for(unsigned i=0;i<6;++i) p.store(a+4*i,uint32_t(r[4+i]));
    } else {
        if(r[5]>15) return invalid;
        if(!r[4] && r[5]) return null_pointer;
        p.pages.require(r[4],r[5],MemoryManager::Read);
        if(!p.load(a+8) || p.load(a+8)>6) return invalid;
        std::memmove(p.memory.data()+a+24,p.memory.data()+r[4],r[5]);
        std::fill(p.memory.data()+a+24+r[5],p.memory.data()+a+40,0);
        p.store(a+40,r[5]);
    }
    return 0;
}
}
HostCall spurs_function(uint32_t nid) {
    extern HostCall taskset_function(uint32_t);
    extern HostCall workload_function(uint32_t);
    extern HostCall spurs_event_function(uint32_t);
    extern HostCall spurs_queue_function(uint32_t);
    if(auto fn=spurs_queue_function(nid)) return fn;
    if(auto fn=spurs_event_function(nid)) return fn;
    if(auto fn=workload_function(nid)) return fn;
    if(nid==0xacfc8dbc) return [](Ppu& p){p.gpr[3]=initialize(p,false);};
    if(nid==0xaa6269a8) return [](Ppu& p){p.gpr[3]=initialize(p,true);};
    if(nid==0xca4c4600) return service<0>;
    if(nid==0xc56defb5) return service<1>;
    if(nid==0x39c173fb) return service<2>;
    if(nid==0x6c960f6d) return service<3>;
    if(nid==0x1f402f8f) return service<4>;
    if(nid==0x95180230) return [](Ppu& p){p.gpr[3]=attribute(p,true);};
    if(nid==0x07529113) return [](Ppu& p){p.gpr[3]=attribute(p,false);};
    return taskset_function(nid);
}
}
