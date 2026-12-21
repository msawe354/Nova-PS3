#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

namespace {
constexpr unsigned entry=0x3000,list=0x3800,elf=0x5000,segment=128,segment_bytes=list+16-entry;
constexpr unsigned group_addr=0x1000,taskset_addr=0x2000,args=0x300,task_out=0x380,result=0x384;
constexpr unsigned tag_event=1,list_event=2;
void check(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}
enum Channel : unsigned {
    RdEvent=0,WrMask=1,WrAck=2,Lsa=16,Eah=17,Eal=18,Size=19,Tag=20,Command=21,
    TagMask=22,TagUpdate=23,RdTag=24,RdList=25,ListAck=26
};

unsigned make_elf(nova::Ppu& p) {
    p.store(elf,0x7f454c46);p.store(elf+4,0x01020100);p.store(elf+16,0x00020017);
    p.store(elf+20,1);p.store(elf+24,entry);p.store(elf+28,52);
    p.store(elf+40,0x00340020);p.store(elf+44,0x00010000);
    p.store(elf+52,1);p.store(elf+56,segment);p.store(elf+60,entry);
    p.store(elf+68,segment_bytes);p.store(elf+72,segment_bytes);p.store(elf+76,7);
    auto put=[&](unsigned ls,uint32_t word) {p.store(elf+segment+ls-entry,word);};
    put(list,0x80000004);put(list+4,0x100);
    put(list+8,4);put(list+12,0x110);
    p.store(0x100,0x12345678);p.store(0x110,0x88776655);p.store(0x120,0xfedcba98);

    unsigned pc=entry;
    const auto emit=[&](uint32_t op) {put(pc,op);pc+=4;};
    const auto load=[&](unsigned reg,unsigned value) {emit((0x210u<<21)|(value<<7)|reg);}; // ila
    const auto wr=[&](Channel ch,unsigned value) {
        load(4,value);emit((0x10du<<21)|(ch<<7)|4);
    };
    const auto rd=[&](Channel ch,unsigned reg) {emit((0x0du<<21)|(ch<<7)|reg);};
    const auto count=[&](Channel ch,unsigned reg) {emit((0x0fu<<21)|(ch<<7)|reg);};
    const auto command=[&](unsigned lsa,unsigned ea,unsigned size,unsigned tag,unsigned op) {
        wr(Lsa,lsa);wr(Eal,ea);wr(Size,size);wr(Tag,tag);wr(Command,op);
    };

    wr(Eah,0);
    wr(WrMask,tag_event);
    command(0x6000,list,16,3,0x44); // GETL stalls on its first element.
    wr(TagMask,1u<<3);wr(TagUpdate,2);
    count(RdTag,8);count(RdEvent,9);rd(RdList,10);
    wr(ListAck,3);
    rd(RdTag,11);count(RdTag,12); // Consume the response, without acknowledging Tg.
    const auto event_after_status=pc;
    rd(RdEvent,13);
    wr(WrMask,tag_event|list_event);rd(RdEvent,14);
    wr(WrAck,tag_event);rd(RdEvent,15); // Selective ACK preserves the other event.
    wr(WrAck,list_event);count(RdEvent,16);

    // Reverse the order. ACK must not consume a new tag status response.
    command(0x6040,0x120,4,4,0x40);
    wr(TagMask,1u<<4);wr(TagUpdate,2);rd(RdEvent,17);wr(WrAck,tag_event);
    count(RdTag,18);count(RdEvent,19);rd(RdTag,20);count(RdTag,21);count(RdEvent,22);

    // A fresh request can latch a new event after both previous paths.
    wr(TagMask,1u<<3);wr(TagUpdate,0);
    rd(RdEvent,23);rd(RdTag,24);count(RdEvent,25);
    wr(WrAck,tag_event);count(RdEvent,26);
    load(3,42);emit(0);
    check(pc<=list,"SPU fixture overlaps its DMA list");
    return event_after_status;
}
}

int main() try {
    nova::Ppu p(65536);
    const auto event_after_status=make_elf(p);
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& group=p.sysutil.scheduler->groups[group_addr];
    group.address=group_addr;group.workers.resize(1);
    auto& taskset=group.tasksets[taskset_addr];
    taskset.priorities[0]=1;taskset.contention=1;
    const auto call=[&](uint32_t nid,unsigned a,unsigned b,unsigned c) {
        auto fn=nova::resolve_hle("cellSpurs",nid);
        check(bool(fn),"missing SPURS import");
        p.gpr[3]=taskset_addr;p.gpr[4]=a;p.gpr[5]=b;p.gpr[6]=c;p.gpr[7]=0;
        fn(p);
        return p.gpr[3];
    };
    check(!call(0xe14ca62d,task_out,elf,args),"SPURS CreateTask2 failed");
    auto& worker=group.workers.front();
    check(worker.running && p.load(task_out)==0,"SPURS task not dispatched");
    p.store(result,0xfeedbabe);
    check(!call(0xa7a94892,0,result,0) && p.threads.reschedule && p.load(result)==0xfeedbabe,
          "SPURS JoinTask2 failed to wait");
    unsigned budget=256;
    try {p.threads.schedule(p,&budget);}
    catch(const std::exception&) {
        if(worker.spu.waiting && worker.spu.pc==event_after_status)
            throw std::runtime_error("SPU stuck at RdEventStat: RdTagStat discarded unacknowledged Tg");
        throw;
    }
    const auto& s=worker.spu;
    auto reg=[&](unsigned i) {return s.reg[i][0];};
    check(s.stopped && !worker.running && p.load(result)==42 && taskset.tasks.empty(),
          "PPU did not resume with the guest result");
    for(unsigned i:{8,9,12,16,19,21,22,26}) check(!reg(i),"unready response or duplicate event");
    check(reg(10)==8 && reg(11)==8 && reg(13)==tag_event &&
          reg(14)==(tag_event|list_event) && reg(15)==list_event,
          "consuming status lost a pending event or ACK cleared unrelated state");
    check(reg(17)==tag_event && reg(18)==1 && reg(20)==16,
          "ACK before reading incorrectly consumed the tag status");
    check(reg(23)==tag_event && reg(24)==8 && reg(25)==1,
          "fresh request did not latch and retain its own event");
    check(s.word(0x6000)==0x12345678 && s.word(0x6010)==0x88776655 &&
          s.word(0x6040)==0xfedcba98,"incorrect DMA payload or ordering");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
