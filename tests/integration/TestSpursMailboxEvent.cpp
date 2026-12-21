#include "core/Emulator.hpp"
#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

namespace {
constexpr unsigned entry=0x3000,elf=0x5000,segment=128;
constexpr unsigned group_addr=0x1000,taskset_addr=0x2000,args=0x300,task_out=0x380,result=0x384;
constexpr unsigned sender=0x600,sender_status=0x680,worker_id=0x1100;
constexpr unsigned mailbox_event=0x10;
enum Channel : unsigned {RdEvent=0,WrMask=1,WrAck=2,RdInbox=29};
struct Checkpoints {unsigned first_wait,more_words,next_wait,masked_wait;};
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}

Checkpoints make_spu_elf(nova::Ppu& p) {
    unsigned pc=entry;
    const auto emit=[&](uint32_t op) {p.store(elf+segment+pc-entry,op);pc+=4;};
    const auto load=[&](unsigned reg,unsigned value) {emit((0x210u<<21)|(value<<7)|reg);}; // ila
    const auto wr=[&](Channel ch,unsigned value) {
        load(4,value);emit((0x10du<<21)|(ch<<7)|4);
    };
    const auto rd=[&](Channel ch,unsigned reg) {emit((0x0du<<21)|(ch<<7)|reg);};
    const auto count=[&](Channel ch,unsigned reg) {emit((0x0fu<<21)|(ch<<7)|reg);};

    wr(WrMask,mailbox_event);count(RdEvent,8);
    const auto first_wait=pc;
    rd(RdEvent,9);wr(WrAck,mailbox_event);count(RdEvent,10);
    // Keep the first word queued after ACK, and wait until a second arrives.
    const auto more_words=pc;
    count(RdInbox,11);
    emit((0x3e0u<<21)|(2u<<14)|(11u<<7)|12u); // ceqi r12,r11,2
    const auto back=uint16_t((int(more_words)-int(pc))/4);
    emit((0x100u<<21)|(unsigned(back)<<7)|12u); // brz r12,more_words
    count(RdEvent,13);
    rd(RdInbox,14);rd(RdInbox,15);count(RdInbox,16);count(RdEvent,17);
    const auto next_wait=pc;
    rd(RdEvent,18);wr(WrAck,0x09); // Tg/Qv ACK must not clear Mb.
    rd(RdInbox,19);count(RdInbox,20);
    rd(RdEvent,21); // Draining the FIFO does not acknowledge Mb.
    wr(WrAck,mailbox_event);count(RdEvent,22);

    wr(WrMask,0);
    const auto masked_wait=pc;
    rd(RdInbox,24);count(RdEvent,25);
    wr(WrMask,mailbox_event);rd(RdEvent,26);
    wr(WrAck,mailbox_event);count(RdEvent,27);
    load(3,42);emit(0);

    p.store(elf,0x7f454c46);p.store(elf+4,0x01020100);p.store(elf+16,0x00020017);
    p.store(elf+20,1);p.store(elf+24,entry);p.store(elf+28,52);
    p.store(elf+40,0x00340020);p.store(elf+44,0x00010000);
    p.store(elf+52,1);p.store(elf+56,segment);p.store(elf+60,entry);
    p.store(elf+68,pc-entry);p.store(elf+72,pc-entry);p.store(elf+76,5);
    return {first_wait,more_words,next_wait,masked_wait};
}

void send_from_ppu(nova::Ppu& p,unsigned word) {
    // Real guest instructions call sys_spu_thread_write_spu_mb and store its status.
    constexpr unsigned sc=0x44000002;
    const std::array<uint32_t,8> code={
        0x38600000|worker_id, 0x38800000|word, 0x39600000|190u, sc,
        0x90600000|sender_status, 0x38600000, 0x39600003, sc
    };
    for(unsigned i=0;i<code.size();++i) p.store(sender+i*4,code[i]);
    p.store(sender_status,0xfeedbabe);p.pc=sender;
    check(nova::execute(p,32)==0 && p.load(sender_status)==0,"PPU mailbox syscall failed");
}
}

int main() try {
    nova::Ppu p(65536);
    const auto stops=make_spu_elf(p);
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& scheduler=*p.sysutil.scheduler;
    auto& group=scheduler.groups[group_addr];
    group.address=group_addr;group.workers.resize(1);
    auto& worker=group.workers[0];worker.id=worker_id;
    auto& taskset=group.tasksets[taskset_addr];
    taskset.priorities[0]=1;taskset.contention=1;
    const auto call=[&](uint32_t nid,unsigned a,unsigned b,unsigned c) {
        const auto fn=nova::resolve_hle("cellSpurs",nid);
        check(bool(fn),"missing SPURS import");
        p.gpr[3]=taskset_addr;p.gpr[4]=a;p.gpr[5]=b;p.gpr[6]=c;p.gpr[7]=0;
        fn(p);
        return p.gpr[3];
    };
    check(!call(0xe14ca62d,task_out,elf,args) && worker.running && p.load(task_out)==0,
          "SPURS did not launch the synthetic task");
    const auto& s=worker.spu;
    const auto reg=[&](unsigned r) {return s.reg[r][0];};
    const auto advance=[&](unsigned pc,bool waiting,const char* failure) {
        for(unsigned i=0;i<64;++i) {
            if(worker.running && s.pc==pc && s.waiting==waiting) return;
            scheduler.tick(&p);
        }
        throw std::runtime_error(failure);
    };

    advance(stops.first_wait,true,"SPU did not block on an empty mailbox");
    check(!reg(8) && s.inbox.empty(),"premature Mb");
    send_from_ppu(p,21);
    advance(stops.more_words,false,"PPU enqueued a word but SPU stayed at RdEventStat");
    check(reg(9)==mailbox_event && !reg(10) && s.inbox.size()==1,"Mb or its ACK was lost");

    send_from_ppu(p,22);
    advance(stops.next_wait,true,"SPU did not block again after draining the mailbox");
    check(!reg(13) && !reg(16) && !reg(17) && s.inbox.empty(),
          "sending to a nonempty mailbox raised a second Mb");
    check(reg(14)==21 && reg(15)==22,"PPU words were not delivered FIFO");

    send_from_ppu(p,23);
    advance(stops.masked_wait,true,"refilling an empty mailbox did not wake SPU a second time");
    check(reg(18)==mailbox_event && reg(19)==23 && !reg(20) &&
          reg(21)==mailbox_event && !reg(22),"Mb did not survive mailbox read until its own ACK");

    send_from_ppu(p,24);
    p.store(result,0xfeedbabe);
    check(!call(0xa7a94892,0,result,0) && p.threads.reschedule && p.load(result)==0xfeedbabe,
          "PPU did not wait for the SPURS result");
    unsigned budget=128;
    p.threads.schedule(p,&budget);
    check(s.stopped && !worker.running && p.load(result)==42 && taskset.tasks.empty(),
          "SPURS task did not finish and release the PPU join");
    check(reg(24)==24 && !reg(25) && reg(26)==mailbox_event && !reg(27),
          "masked Mb was exposed early, not latched or not acknowledged");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
