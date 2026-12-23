#include "kernel/LV2Kernel.hpp"
#include <iostream>

namespace {
using namespace nova;
constexpr uint32_t unsupported=0x80010003,invalid=0x80010002,missing=0x80010005,
    deadlock=0x80010008,permission=0x80010009,busy=0x8001000a,timeout=0x8001000b,fault=0x8001000d;
void check(bool c,const char* msg){if(!c) throw std::runtime_error(msg);}
struct Fixture {
    Ppu p{65536};Lv2 lv{};
    uint32_t call(unsigned op,uint64_t a,uint64_t b=0) {
        auto& r=p.gpr;r[11]=op;r[3]=a;r[4]=b;lv.dispatch(p);return uint32_t(r[3]);
    }
    uint32_t create(uint32_t protocol,uint32_t rec=0x20) {
        p.store(128,protocol);p.store(132,rec);p.store(136,0x200);p.store(140,0x2000);
        check(!call(100,64,128),"mutex create");return p.load(64);
    }
    void child(uint32_t id,uint32_t prio){
        ThreadState t;t.id=id;t.priority=prio;p.threads.other.emplace(id,t);
    }
};
void order(uint32_t policy,unsigned p2,unsigned p1,unsigned first,bool change=false) {
    Fixture f;auto& p=f.p;p.id=3;
    const auto id=f.create(policy);check(!f.call(102,id),"owner lock");
    f.child(2,p2);p.threads.schedule(p);check(p.id==2,"first waiter");
    check(!f.call(102,id),"first park");
    f.child(1,p1);p.threads.schedule(p);check(p.id==3,"owner resumed");
    p.threads.schedule(p);check(p.id==1,"second waiter");
    check(f.call(103,id)==busy,"trylock must not park");
    check(f.call(104,id)==permission,"non-owner released lock");
    check(!f.call(102,id),"second park");p.threads.schedule(p);check(p.id==3,"owner missing");
    if(change) check(!f.call(47,2,20),"live priority update");
    check(f.call(101,id)==busy,"destroyed contended lock");
    check(!f.call(104,id) && f.call(103,id)==busy,"unlock allowed immediate steal");
    p.threads.schedule(p);
    check(p.id==first && p.gpr[3]==0,"wrong first owner (arrival order vs live priority)");
    check(!f.call(104,id),"awoken waiter not genuine owner");
    check(f.call(104,id)==permission,"previous owner still holds lock");
}
void expiry() {
    Fixture f;auto& p=f.p;auto id=f.create(1);check(!f.call(102,id),"lock");
    f.child(2,500);p.threads.schedule(p);check(p.id==2,"waiter");
    check(!f.call(102,id,60000000),"finite lock");p.threads.schedule(p);check(p.id==1,"owner");
    uint64_t wake=UINT64_MAX;auto& waiter=p.threads.other.at(2);
    check(!p.threads.kernel_mutexes.blocked(waiter,UINT64_MAX-1,wake) && waiter.gpr[3]==timeout,"timeout lost");
    check(!f.call(104,id) && !f.call(101,id),"timed-out waiter inherited lock");
}
void bounds() {
    Fixture f;auto& p=f.p;auto id=f.create(2,0x10);
    check(!f.call(102,id) && !f.call(103,id) && !f.call(102,id),"recursion");
    check(!f.call(104,id) && !f.call(104,id) && f.call(101,id)==busy,"early last-release");
    check(!f.call(104,id) && f.call(104,id)==permission && !f.call(101,id),"final release");
    check(f.call(102,id)==missing && f.call(101,id)==missing,"stale handle");
    id=f.create(1);check(!f.call(103,id) && f.call(103,id)==deadlock &&
        f.call(102,id,1)==deadlock && !f.call(104,id),"nonrecursive self-lock");
    p.store(64,0xdeadbeef);
    check(f.call(100,0,128)==fault && f.call(100,64,65508)==fault,"invalid output/partial attr");
    p.pages.protect(4096,4096,MemoryManager::Read);
    check(f.call(100,4096,128)==fault,"read-only output");
    p.store(128,3);check(f.call(100,64,128)==unsupported,"inherited prio silently downgraded");
    p.store(128,2);p.store(132,123);check(f.call(100,64,128)==invalid,"bad recursion");
    p.store(132,0x20);p.store(136,0x100);check(f.call(100,64,128)==unsupported,"IPC silently downgraded");
    p.store(136,0x200);p.store(140,0x1000);check(f.call(100,64,128)==unsupported,"adaptive silently downgraded");
    check(p.load(64)==0xdeadbeef,"bad create mutated output");
}
}
int main() try {
    order(1,800,200,2);order(2,800,200,1);order(2,800,800,2);order(2,800,200,2,true);
    expiry();bounds();
    std::cout<<"LV2 mutex ownership, recursion, no stealing, FIFO/priority/ties and deadline boundaries passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
