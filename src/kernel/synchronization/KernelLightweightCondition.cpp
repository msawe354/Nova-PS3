#include "hle/HLEModule.hpp"
namespace nova {
namespace {
uint32_t condition(Ppu& p,uint32_t op) {
    auto addr=p.gpr[3];
    if(!addr || addr%4) return 0x80010002;
    if(op==0xda0eb71a) {
        auto mutex=p.gpr[4];
        if(!mutex || !p.gpr[5]) return 0x8001000d;
        p.translate(mutex,24,MemoryManager::Read);
        p.translate(p.gpr[5],8,MemoryManager::Read);
        p.translate(addr,8,MemoryManager::Write);
        if(p.load(mutex+16)!=mutex) return 0x80010002;
        p.store(addr,mutex); p.store(addr+4,addr);
        return 0;
    }
    if(p.load(addr+4)!=addr) return 0x80010005;
    auto mutex=p.load(addr);
    if(op==0x2a6d9d51) {
        if(p.load(mutex)!=p.id) return 0x80010009;
        p.depth=p.load(mutex+12);
        p.store(mutex+12,0); p.store(mutex,UINT32_MAX);
        p.condition=addr; p.mutex=mutex;
        p.deadline=p.gpr[4]?thread_clock()+p.gpr[4]:0;
        p.threads.reschedule=true;
        return 0;
    }
    for(auto& [id,t]:p.threads.other) {
        if(t.condition!=addr) continue;
        if(op==0x1c9a942c) return 0x8001000a;
        t.condition=0; t.deadline=0;
        if(op!=0xe9a1bd84) break;
    }
    if(op==0x1c9a942c) {p.store(addr,0);p.store(addr+4,0);}
    return 0;
}
template<uint32_t Id> void run(Ppu& p) {p.gpr[3]=condition(p,Id);}
}
HostCall condition_function(uint32_t nid) {
    switch(nid) {
    case 0xda0eb71a: return run<0xda0eb71a>;
    case 0x1c9a942c: return run<0x1c9a942c>;
    case 0x2a6d9d51: return run<0x2a6d9d51>;
    case 0xef87a695: return run<0xef87a695>;
    case 0xe9a1bd84: return run<0xe9a1bd84>;
    default: return nullptr;
    }
}
}
