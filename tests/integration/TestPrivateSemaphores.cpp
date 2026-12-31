#include "kernel/LV2Kernel.hpp"
#include <iostream>
namespace {
using namespace nova;
constexpr uint32_t invalid=0x80010002,missing=0x80010005,busy=0x8001000a,timeout=0x8001000b,fault=0x8001000d;
void check(bool ok,const char* m){if(!ok) throw std::runtime_error(m);}
struct Fixture {
    Ppu p{65536};Lv2 lv{};
    uint32_t call(unsigned op,uint64_t a=0,uint64_t b=0,uint64_t c=0,uint64_t d=0) {
        auto& r=p.gpr;r[11]=op;r[3]=a;r[4]=b;r[5]=c;r[6]=d;lv.dispatch(p);return uint32_t(r[3]);
    }
    uint32_t create(unsigned protocol) {
        p.store(128,protocol);p.store(132,0x200);
        check(!call(90,64,128,0,1),"create");return p.load(64);
    }
    void child(unsigned id,unsigned priority) {
        ThreadState t;t.id=id;t.priority=priority;p.threads.other.emplace(id,t);
    }
};
void order(unsigned protocol,bool reprioritize=false) {
    Fixture f;auto& p=f.p;
    auto id=f.create(protocol);
    p.priority=1500;f.child(2,500);f.child(3,1000);
    check(!f.call(92,id,0) && p.threads.reschedule,"first wait not parked");
    p.threads.schedule(p);check(p.id==2,"second PPU not scheduled");
    check(!f.call(92,id,0),"second wait failed");p.threads.schedule(p);check(p.id==3,"producer not scheduled");
    if(reprioritize) check(!f.call(47,1,250),"change blocked PPU priority");
    check(f.call(91,id)==busy && f.call(93,id)==busy,"busy state");
    check(f.call(94,id,4)==busy && !f.call(114,id,68) && !p.load(68),"overflow mutated count");
    check(!f.call(94,id,1) && !f.call(114,id,68) && !p.load(68),"handoff should not advertise a permit");
    check(f.call(93,id)==busy,"trywait stole an assigned permit");
    p.threads.schedule(p);check(p.id==(protocol==1 || reprioritize?1u:2u) && p.gpr[3]==0,"incorrect wake order");
    check(!f.call(94,id,2) && !f.call(114,id,68) && p.load(68)==1,"post did not wake and retain remainder");
    check(!f.call(91,id),"resolved waiter prevented destroy");
    check(f.call(114,id,68)==missing,"stale handle accepted");
}
void expiry() {
    Fixture f;auto& p=f.p;auto id=f.create(1);f.child(2,1000);
    check(!f.call(92,id,60000000),"finite wait");p.threads.schedule(p);check(p.id==2,"producer");
    // Artificially advance only the tested wait's deadline; never sleep on host timing.
    uint64_t next=UINT64_MAX;
    auto& waiter=p.threads.other.at(1);
    check(!p.threads.semaphores.blocked(waiter,UINT64_MAX-1,next) && waiter.gpr[3]==timeout,"finite deadline");
    check(!f.call(94,id,1) && !f.call(93,id),"expired waiter absorbed next post");
}
void invalid_inputs() {
    Fixture f;auto& p=f.p;p.store(64,0x12345678);p.store(128,2);p.store(132,0x200);
    check(f.call(90,0,128,0,1)==fault && f.call(90,64,65524,0,1)==fault,"bad output/partial input");
    check(f.call(90,64,128,2,1)==invalid && f.call(90,64,128,0,0)==invalid,"bad counts");
    p.store(128,3);check(f.call(90,64,128,0,1)==invalid,"bad protocol");
    p.store(128,2);p.store(132,0x100);check(f.call(90,64,128,0,1)==0x80010003,"IPC silently treated as private");
    check(p.load(64)==0x12345678,"failed create wrote handle");
    auto id=f.create(2);check(f.call(94,id,0)==invalid && f.call(94,id,UINT32_MAX)==invalid,"bad post count");
    p.pages.protect(4096,4096,MemoryManager::Read);
    check(f.call(114,id,4096)==fault && f.call(90,4096,128,0,1)==fault,"read-only outputs");
    check(f.call(92,id,UINT64_MAX)==invalid && !f.call(91,id),"invalid timeout left waiter");
}
}
int main() try {
    order(1);order(2);order(2,true);expiry();invalid_inputs();
    std::cout<<"LV2 FIFO/priority wakeups, timeout, atomic handoff and failure boundaries passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
