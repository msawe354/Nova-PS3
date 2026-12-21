#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

namespace {
constexpr unsigned entry=0x3000,first_list=0x4000,other_list=0x4100;
constexpr unsigned elf=0x5000,segment=128,segment_bytes=other_list+16-entry;
constexpr unsigned group_address=0x1000,taskset_address=0x2000,args=0x300,task_out=0x380,result=0x384;
constexpr unsigned queue_event=0x08,tag_event=0x01;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}

unsigned make_elf(nova::Ppu& p) {
    p.store(elf,0x7f454c46);p.store(elf+4,0x01020100);p.store(elf+16,0x00020017);
    p.store(elf+20,1);p.store(elf+24,entry);p.store(elf+28,52);
    p.store(elf+40,0x00340020);p.store(elf+44,0x00010000);
    p.store(elf+52,1);p.store(elf+56,segment);p.store(elf+60,entry);
    p.store(elf+68,segment_bytes);p.store(elf+72,segment_bytes);p.store(elf+76,7);
    auto put=[&](unsigned ls,uint32_t word) {p.store(elf+segment+ls-entry,word);};
    constexpr std::array<uint32_t,6> first={0x80000004,0x100,0x80000004,0x110,4,0x120};
    constexpr std::array<uint32_t,4> other={0x80000004,0x100,4,0x120};
    for(unsigned i=0;i<first.size();++i) put(first_list+4*i,first[i]);
    for(unsigned i=0;i<other.size();++i) put(other_list+4*i,other[i]);
    p.store(0x100,0x11223344);p.store(0x110,0x55667788);p.store(0x120,0x99aabbcc);

    unsigned pc=entry;
    const auto emit=[&](uint32_t op) {put(pc,op);pc+=4;};
    const auto load=[&](unsigned reg,unsigned value) {emit((0x210u<<21)|(value<<7)|reg);}; // ila
    const auto wr=[&](unsigned ch,unsigned value) {
        load(4,value);emit((0x10du<<21)|(ch<<7)|4);
    };
    const auto count=[&](unsigned ch,unsigned reg) {emit((0x0fu<<21)|(ch<<7)|reg);};
    const auto rd=[&](unsigned ch,unsigned reg) {emit((0x0du<<21)|(ch<<7)|reg);};
    const auto submit=[&](unsigned tag) {
        wr(16,0x6000+64*tag);wr(18,tag?other_list:first_list);wr(19,tag?16:24);wr(20,tag);
        wr(21,0x44); // GETL
    };
    wr(17,0); // MFC EAH
    wr(1,queue_event|tag_event);
    for(unsigned tag=0;tag<16;++tag) submit(tag);
    count(21,8);count(0,9); // Full and no Qv.
    wr(22,1);wr(23,2); // ALL query for tag 0; it is still paused.
    count(24,10);
    wr(26,31);count(0,11); // Wrong ACK cannot free a slot.
    wr(26,0);count(21,12);count(0,13);count(24,14); // Second pause, still full.

    wr(1,0);wr(26,0);count(0,15); // Release occurs while masked.
    wr(1,queue_event);
    const auto first_wait=pc;
    rd(0,16); // Require Qv independently; tag readiness alone cannot satisfy this wait.
    wr(1,queue_event|tag_event);rd(0,27);count(21,17);
    wr(2,queue_event);rd(0,18);rd(24,19);wr(2,tag_event);count(0,20);
    wr(26,1);count(0,21);count(21,22); // Already non-full: no new Qv.
    submit(16);submit(17);count(21,23);
    wr(26,16);rd(0,24);count(21,25); // A subsequent full-to-not-full edge is distinct.
    wr(2,queue_event);count(0,26);
    load(3,42);emit(0); // STOP
    check(pc<=first_list,"synthetic SPU program overlaps its descriptors");
    return first_wait;
}
}

int main() try {
    nova::Ppu p(65536);
    const auto first_wait=make_elf(p);
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& group=p.sysutil.scheduler->groups[group_address];
    group.address=group_address;
    group.workers.resize(1);
    auto& taskset=group.tasksets[taskset_address];
    taskset.priorities[0]=1;taskset.contention=1;
    const auto call=[&](uint32_t nid,unsigned a,unsigned b,unsigned c) {
        auto fn=nova::resolve_hle("cellSpurs",nid);
        check(bool(fn),"missing SPURS HLE");
        p.gpr[3]=taskset_address;p.gpr[4]=a;p.gpr[5]=b;p.gpr[6]=c;p.gpr[7]=0;
        fn(p);
        return p.gpr[3];
    };
    check(!call(0xe14ca62d,task_out,elf,args),"could not create synthetic SPU ELF task");
    auto& worker=group.workers[0];
    check(worker.running && p.load(task_out)==0,"SPURS did not dispatch the task");
    p.store(result,0xfeedbabe);
    check(!call(0xa7a94892,0,result,0) && p.threads.reschedule && p.load(result)==0xfeedbabe,
          "PPU did not wait for the running task");
    unsigned budget=512;
    try {p.threads.schedule(p,&budget);}
    catch(const std::exception&) {
        if(worker.spu.waiting && worker.spu.pc==first_wait)
            throw std::runtime_error("SPU stuck at RdEventStat after final DMA ACK released a slot");
        throw;
    }
    const auto& s=worker.spu;
    const auto reg=[&](unsigned i) {return s.reg[i][0];};
    check(!worker.running && s.stopped && p.load(result)==42 && taskset.tasks.empty(),
          "PPU did not resume once with the SPURS task result");
    for(unsigned reg_id:{8,9,10,11,12,13,14,15,20,21,23,26})
        check(!reg(reg_id),"premature or duplicate readiness/status was observed");
    check(reg(16)==queue_event && reg(27)==(queue_event|tag_event) && reg(17)==1 &&
          reg(18)==tag_event && reg(19)==1,"slot and tag events did not follow final DMA completion");
    check(reg(22)==2 && reg(24)==queue_event && reg(25)==1,"refilled MFC queue lost its next edge");
    check(s.word(0x6000)==0x11223344 && s.word(0x6010)==0x55667788 &&
          s.word(0x6020)==0x99aabbcc,"ordered DMA payload was not visible at task completion");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
