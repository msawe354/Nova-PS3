#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
namespace {
using Group=SpursScheduler::Group;
using Flag=Group::EventFlag;
constexpr uint32_t invalid=0x80410902, permission=0x80410909, busy=0x8041090a,
                   state=0x8041090f, alignment=0x80410910, null_pointer=0x80410911;

// Only the event bits are shared through guest memory. Queue ownership and the
// single pending PPU wait live in the group and are confined to its scheduler.
uint16_t read_bits(Ppu& p,uint32_t address) {
    const auto offset=p.translate(address,2,MemoryManager::Read);
    return (uint16_t(p.memory[offset])<<8)|p.memory[offset+1];
}
void write_bits(Ppu& p,uint32_t address,uint16_t bits) {
    const auto offset=p.translate(address,2,MemoryManager::Write);
    p.memory[offset]=bits>>8;
    p.memory[offset+1]=bits&255;
}
bool deliver(Ppu& p,uint32_t address,Flag& flag,Flag::Wait request) {
    const uint16_t bits=read_bits(p,address);
    const uint16_t matched=bits&request.mask;
    if(!matched || (!request.any && matched!=request.mask)) return false;
    write_bits(p,request.output,matched);
    if(flag.clear_mode==0) write_bits(p,address,bits&~matched);
    return true;
}
uint32_t init(Ppu& p) {
    auto group=p.gpr[3],taskset=p.gpr[4],addr=p.gpr[5],clear=p.gpr[6],direction=p.gpr[7];
    if(!addr || (!group && !taskset)) return null_pointer;
    if((addr|group|taskset)&127) return alignment;
    if((group && taskset) || group>UINT32_MAX || taskset>UINT32_MAX || addr>UINT32_MAX ||
        clear>1 || direction>3) return invalid;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler) return state;
    Group* owner=nullptr;
    for(auto& [base,g]:scheduler->groups) {
        if(group==base || (taskset && g.tasksets.contains(taskset))) owner=&g;
        if((addr>=base && addr<base+4096ull) || g.tasksets.contains(addr)) return invalid;
        if(auto it=g.events.find(addr);it!=g.events.end() &&
           (it->second.attached || &g!=owner)) return busy;
    }
    if(!owner) return state;
    if(owner->events.size()>=4096 && !owner->events.contains(addr)) return busy;
    const auto dst=p.translate(addr,128,MemoryManager::Write);
    owner->events[addr]=Flag{uint32_t(taskset),uint32_t(clear),uint32_t(direction),false,{}};
    std::fill_n(p.memory.data()+dst,128,0);
    return 0;
}

uint32_t operate(Ppu& p,uint32_t nid) {
    auto addr=p.gpr[3],arg=p.gpr[4],mode=p.gpr[5];
    if(!addr) return null_pointer;
    if(addr&127) return alignment;
    if(addr>UINT32_MAX || !p.sysutil.scheduler) return state;
    Flag* flag=nullptr;
    for(auto& [base,g]:p.sysutil.scheduler->groups) {
        auto found=g.events.find(addr);
        if(found!=g.events.end()) {flag=&found->second;break;}
    }
    if(!flag) return state;
    const bool receive=flag->direction==1 || flag->direction==3;
    switch(nid) {
    case 0x87630976: // Attach a queue for the PPU waiter.
        if(!receive) return permission;
        if(flag->attached) return busy;
        flag->attached=true;
        return 0;
    case 0x22aab31d:
        if(!flag->attached) return state;
        if(flag->waiter) return busy;
        flag->attached=false;
        return 0;
    case 0xf5507729:
        if(flag->direction<2) return permission;
        write_bits(p,addr,read_bits(p,addr)|uint16_t(arg));
        if(flag->waiter && deliver(p,addr,*flag,*flag->waiter)) {
            flag->waiter.reset();
            p.threads.reschedule=true;
        }
        return 0;
    case 0x4ac7bae4:
        write_bits(p,addr,read_bits(p,addr)&~uint16_t(arg));
        return 0;
    case 0x373523d4:
    case 0x6d2d9339: {
        const bool block=nid==0x373523d4;
        if(!receive) return permission;
        if(!arg) return null_pointer;
        if(arg&1) return alignment;
        if(arg>UINT32_MAX || mode>1 || (arg>=addr && arg<addr+128)) return invalid;
        if(block && !flag->attached) return state;
        if(flag->waiter) return busy;
        auto mask=read_bits(p,arg);
        if(!mask) return invalid;
        p.translate(arg,2,MemoryManager::Write);
        Flag::Wait request{p.id,uint32_t(arg),mask,mode==1};
        if(deliver(p,addr,*flag,request)) return 0;
        if(!block) return busy;
        flag->waiter=request;
        p.threads.reschedule=true;
        return 0;
    }
    case 0x4d1e9373:
    case 0x890f9e5a:
    case 0x947efb0b:
        if(!arg) return null_pointer;
        if(arg&3) return alignment;
        p.translate(arg,4,MemoryManager::Write);
        p.store(arg,nid==0x4d1e9373?flag->clear_mode:nid==0x890f9e5a?flag->direction:flag->taskset);
        return 0;
    default:return invalid;
    }
}
template<uint32_t Id> void call(Ppu& p) { p.gpr[3]=operate(p,Id); }
}

bool SpursScheduler::event_ready(Ppu& p,uint32_t thread) {
    for(auto& [base,g]:groups) for(auto& [addr,flag]:g.events) {
        if(!flag.waiter || flag.waiter->thread!=thread) continue;
        if(!deliver(p,addr,flag,*flag.waiter)) return false;
        flag.waiter.reset();
    }
    return true;
}

HostCall spurs_event_function(uint32_t nid) {
    switch(nid) {
    case 0x5ef96465:return [](Ppu& p){p.gpr[3]=init(p);};
    case 0x87630976:return call<0x87630976>;
    case 0x22aab31d:return call<0x22aab31d>;
    case 0x373523d4:return call<0x373523d4>;
    case 0x6d2d9339:return call<0x6d2d9339>;
    case 0x4ac7bae4:return call<0x4ac7bae4>;
    case 0xf5507729:return call<0xf5507729>;
    case 0x4d1e9373:return call<0x4d1e9373>;
    case 0x890f9e5a:return call<0x890f9e5a>;
    case 0x947efb0b:return call<0x947efb0b>;
    default:return nullptr;
    }
}
}
