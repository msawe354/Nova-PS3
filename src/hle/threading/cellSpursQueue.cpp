#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
namespace {
using Group=SpursScheduler::Group;
using Queue=Group::Queue;
constexpr uint32_t invalid=0x80410902,denied=0x80410909,busy=0x8041090a,
                   state=0x8041090f,alignment=0x80410910,nullptr_error=0x80410911;

// Each side has a committed sequence and a reservation cursor. The guest
// SPU can reserve a slot and complete its DMA after the PPU resumes.
uint32_t initialize(Ppu& p) {
    const auto& r=p.gpr;
    const uint64_t owner=r[3]&~1ull,addr=r[4],buffer=r[5],size=r[6],depth=r[7],direction=r[8];
    if(!owner || !addr || !buffer) return nullptr_error;
    if(((owner|addr)&127) || ((buffer|size)&15)) return alignment;
    if(owner>UINT32_MAX || addr>UINT32_MAX || buffer>UINT32_MAX || !size || size>16384 ||
       !depth || depth>32767 || direction>3) return invalid;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler) return state;
    Group* group=nullptr;
    uint32_t taskset=0;
    for(auto& [base,g]:scheduler->groups) {
        if(base==owner) group=&g;
        if(g.tasksets.contains(owner)) {group=&g;taskset=owner;}
        if((addr>=base && addr<base+4096ull) || g.events.contains(addr) || g.tasksets.contains(addr))
            return invalid;
        if(auto it=g.queues.find(addr);it!=g.queues.end() &&
            (&g!=group || it->second.attached || !it->second.waiters.empty())) return busy;
    }
    if(!group) return state;
    if(group->queues.size()>=4096 && !group->queues.contains(addr)) return busy;
    const auto header=p.translate(addr,128,MemoryManager::Write);
    const auto data=p.translate(buffer,depth*size,MemoryManager::Write);
    if(data<header+128 && header<data+depth*size) return invalid;
    group->queues[addr]=Queue{taskset,uint32_t(buffer),uint32_t(size),uint32_t(depth),uint32_t(direction),false,{}};
    std::fill_n(p.memory.data()+header,128,0);
    p.store(addr+16,size);
    p.store(addr+20,depth);
    p.store(addr+28,buffer);
    p.store(addr+36,direction);
    return 0;
}

uint32_t transfer(Ppu& p,uint32_t address,Queue& q,uint32_t buffer,bool push) {
    auto get=p.load(address)>>16,put=p.load(address+8)>>16;
    auto index=address+(push?8:0);
    auto reserved=p.load(index+4)&65535;
    const auto modulus=q.depth*2;
    if(get>=modulus || put>=modulus || reserved>=modulus) return state;
    if(reserved!=(push?put:get)) return busy;
    auto used=(put+modulus-get)%modulus;
    if(used>q.depth) return state;
    if(push?used==q.depth:!used) return busy;
    const auto cursor=push?put:get;
    const auto slot=q.buffer+(cursor%q.depth)*q.size;
    auto src=p.translate(push?buffer:slot,q.size,MemoryManager::Read);
    auto dst=p.translate(push?slot:buffer,q.size,MemoryManager::Write);
    p.translate(index,8,MemoryManager::Write);
    std::memmove(p.memory.data()+dst,p.memory.data()+src,q.size);
    auto next=(cursor+1)%modulus;
    p.store(index,(next<<16)|(p.load(index)&65535));
    p.store(index+4,(p.load(index+4)&0xffff0000)|next);
    return 0;
}

uint32_t operation(Ppu& p,uint32_t nid) {
    if(nid==0x011ee38b) return initialize(p);
    auto addr=p.gpr[3],buffer=p.gpr[4],block=p.gpr[5];
    if(!addr) return nullptr_error;
    if(addr&127) return alignment;
    if(addr>UINT32_MAX || !p.sysutil.scheduler) return state;
    for(auto& [base,g]:p.sysutil.scheduler->groups) {
        auto it=g.queues.find(addr);
        if(it==g.queues.end()) continue;
        auto& q=it->second;
        if(nid==0x1656d49f || nid==0x73e06f91) {
            const bool attach=nid==0x1656d49f;
            if(q.attached==attach) return state;
            if(!q.waiters.empty()) return busy;
            q.attached=attach;
            return 0;
        }
        if(nid==0xb792ca1a) {
            if(!buffer) return nullptr_error;
            p.store(buffer,q.taskset);
            return 0;
        }
        if(!buffer) return nullptr_error;
        if(buffer&15) return alignment;
        if(buffer>UINT32_MAX || block>3) return invalid;
        const bool push=nid==0x8a85674d;
        if(q.direction!=3 && q.direction!=(push?2u:1u)) return denied;
        auto result=transfer(p,addr,q,buffer,push);
        if(result==busy && (block&1)) {
            if((block&2) && !q.attached) return state;
            p.translate(buffer,q.size,push?MemoryManager::Read:MemoryManager::Write);
            q.waiters.push_back({p.id,uint32_t(buffer),push});
            p.threads.reschedule=true;
            return 0;
        }
        if(!result && !q.waiters.empty()) p.threads.reschedule=true;
        return result;
    }
    return state;
}
template<uint32_t Id> void run(Ppu& p) { p.gpr[3]=operation(p,Id); }
}

bool SpursScheduler::queue_ready(Ppu& p,uint32_t thread) {
    for(auto& [base,g]:groups) {
        auto shutdown=g.shutdown_waits.find(thread);
        if(shutdown!=g.shutdown_waits.end()) {
            if(g.workloads.at(shutdown->second).running) return false;
            g.shutdown_waits.erase(shutdown);
        }
        for(auto& [addr,q]:g.queues) {
            for(auto it=q.waiters.begin();it!=q.waiters.end();++it) {
                if(it->thread!=thread) continue;
                if(std::any_of(q.waiters.begin(),it,[&](auto& w){return w.push==it->push;})) return false;
                auto result=transfer(p,addr,q,it->buffer,it->push);
                if(result==busy) return false;
                p.threads.other.at(thread).gpr[3]=result;
                q.waiters.erase(it);
                return true;
            }
        }
    }
    return true;
}

HostCall spurs_queue_function(uint32_t nid) {
    switch(nid) {
    case 0x011ee38b:return run<0x011ee38b>;
    case 0x1656d49f:return run<0x1656d49f>;
    case 0x73e06f91:return run<0x73e06f91>;
    case 0x8a85674d:return run<0x8a85674d>;
    case 0x35dae22b:return run<0x35dae22b>;
    case 0xb792ca1a:return run<0xb792ca1a>;
    default:return nullptr;
    }
}
}
