#include "hle/HLEModule.hpp"
#include "kernel/LV2Kernel.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

namespace {
using W=uint32_t;
constexpr W group_address=0x1000,set_address=0x2000,elf=0x5000,entry=0x3000,
    args=0x300,tid=0x380,result=0x384,worker_id=0x1133;
void check(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
void image(nova::Ppu& p) {
    // Original SPU ELF: RdSigNotify1 -> r8; RdEventStat -> r9; ACK; then
    // RdSigNotify2 -> r3 (returned to the joining PPU).
    constexpr W code[]={(0x210u<<21)|(0x300u<<7)|4,(0x10du<<21)|(1u<<7)|4,
        (0xdu<<21)|(3u<<7)|8,(0xdu<<21)|9,(0x10du<<21)|(2u<<7)|4,(0xdu<<21)|(4u<<7)|3,0};
    p.store(elf,0x7f454c46);p.store(elf+4,0x01020100);p.store(elf+16,0x00020017);
    p.store(elf+20,1);p.store(elf+24,entry);p.store(elf+28,52);
    p.store(elf+40,0x00340020);p.store(elf+44,0x10000);
    p.store(elf+52,1);p.store(elf+56,128);p.store(elf+60,entry);
    p.store(elf+68,sizeof(code));p.store(elf+72,sizeof(code));p.store(elf+76,5);
    for(unsigned i=0;i<std::size(code);++i) p.store(elf+128+4*i,code[i]);
}
}
int main() try {
    nova::Ppu p(65536);nova::Lv2 lv;
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& sched=*p.sysutil.scheduler;auto& group=sched.groups[group_address];group.address=group_address;
    group.workers.resize(1);auto& worker=group.workers.front();worker.id=worker_id;
    auto& set=group.tasksets[set_address];set.priorities[0]=1;set.contention=1;
    image(p);
    auto call=[&](W nr,W id,W a,W b=0) {
        p.gpr[11]=nr;p.gpr[3]=id;p.gpr[4]=a;p.gpr[5]=b;lv.dispatch(p);return p.gpr[3];
    };
    auto task=[&](W nid,W a,W b,W c=0) {
        p.gpr[3]=set_address;p.gpr[4]=a;p.gpr[5]=b;p.gpr[6]=c;p.gpr[7]=0;
        nova::resolve_hle("cellSpurs",nid)(p);return p.gpr[3];
    };
    auto create=[&] {check(!task(0xe14ca62d,tid,elf,args),"could not create guest task");};
    auto tick=[&] {for(unsigned i=0;i<16;++i) sched.tick(&p);};
    p.store(0x100,0xfeed1234);p.store(0x104,0xdeadbeef);p.store(0x108,0xcafe2408);
    check(!call(187,worker_id,3) && !call(188,worker_id,0x100) && p.load(0x100)==0 &&
          p.load(0x104)==3 && p.load(0x108)==0xcafe2408,"managed signal config must write eight bytes");
    p.store(65532,0xabcdef01);
    check(call(188,worker_id,65532) && p.load(65532)==0xabcdef01 && call(187,worker_id,4) &&
          call(184,worker_id,2,1) && call(184,worker_id+1,0,1),"invalid managed signal arguments accepted");
    check(!call(184,worker_id,0,1) && !call(184,worker_id,0,4),"pre-dispatch signal failed");
    create();tick();
    check(worker.spu.waiting && worker.spu.pc==entry+20 && worker.spu.reg[8][0]==5 &&
          worker.spu.reg[9][0]==0x200,"task start dropped SNR payload, configuration or edge");
    check(!task(0xa7a94892,p.load(tid),result) && p.threads.reschedule,"PPU did not wait for task");
    check(!call(184,worker_id,1,40) && !call(184,worker_id,1,2),"signal2 wake failed");
    unsigned budget=128;p.threads.schedule(p,&budget);
    check(!worker.running && p.load(result)==42 && set.tasks.empty(),"managed SPU join did not return 42");

    // A task can borrow an idle workload's execution context, but the PPU
    // addresses the same worker ID. Its SNR bank must not fork or rewind.
    auto& job=group.workloads[0]; job.code={0x32,0,0,0};job.priority[0]=1;job.maximum=1;job.idle_request=1;
    sched.dispatch(group);check(worker.running && worker.idle_grant,"idle workload not dispatched");
    check(!call(184,worker_id,0,0x80) && !call(184,worker_id,0,1),"idle worker signal failed");
    create();tick();
    check(worker.suspended && worker.spu.waiting && worker.spu.pc==entry+20 && worker.spu.reg[8][0]==0x81,
          "borrowed task lost the worker's pending signal or config");
    check(!call(187,worker_id,2) && !call(184,worker_id,0,0x5a) && !call(184,worker_id,1,42),
          "could not update borrowed worker");tick();
    check(!worker.suspended && worker.running && worker.spu.signals.pending[0]==0x5a &&
          !worker.spu.signals.pending[1] && (worker.spu.events&0x300)==0x300 &&
          !call(188,worker_id,0x100) && p.load(0x104)==2,"restore rewound worker signal state");
    check(!call(184,worker_id,0,0x40) && worker.spu.signals.pending[0]==0x40,
          "restored worker used stale OR mode");
    std::cout<<"managed 64-bit config, SPU ELF signal wake, join=42 and idle workload restore passed\n";
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
