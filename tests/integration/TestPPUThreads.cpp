#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
int main() {
    {
        nova::Ppu cpu(65536);
        nova::Lv2 kernel;
        auto& worker=cpu.threads.other[7];
        worker.joinable=true;
        cpu.gpr[11]=45;cpu.gpr[3]=7;
        if(kernel.dispatch(cpu) || cpu.gpr[3] || worker.joinable) return 57;
        worker.ended=worker.joinable=true;
        cpu.gpr[3]=7;
        if(kernel.dispatch(cpu) || cpu.gpr[3] || !cpu.threads.other.empty()) return 58;
        cpu.joinable=true;cpu.gpr[11]=46;cpu.gpr[3]=32;
        if(kernel.dispatch(cpu) || cpu.gpr[3] || cpu.load(32)!=1) return 59;
        auto before=nova::thread_clock();
        cpu.gpr[11]=141;cpu.gpr[3]=100;
        if(kernel.dispatch(cpu) || !cpu.threads.reschedule || cpu.deadline<before+100) return 51;
        cpu.threads.schedule(cpu);
        if(cpu.deadline || cpu.gpr[3] || nova::thread_clock()<before+100) return 52;
        cpu.gpr[11]=142;cpu.gpr[3]=UINT64_MAX;
        if(kernel.dispatch(cpu) || cpu.gpr[3]!=0x80010002 || cpu.deadline) return 53;
    }
    nova::Ppu p(512*1024);
    p.pages.clear();
    p.pages.map(0,65536,7);
    auto& r=p.gpr;
    auto user=[&](uint32_t id,uint64_t a,uint64_t b=0,uint64_t c=0) {
        r[3]=a; r[4]=b; r[5]=c;
        nova::resolve_hle("sysPrxForUser",id)(p);
        return r[3];
    };
    if(user(0x1573dc3f,512)!=0x80010005 || p.threads.reschedule || p.mutex ||
       user(0xaeb78725,512)!=0x80010005 || p.load(512)!=0) return 54;
    p.store(128,1024); p.store(132,4096);
    p.store(1024,0x38630001); // addi r3,r3,1
    p.store(1028,0x4e800020); // blr
    auto before=p.pages.available();
    r[6]=1000; r[7]=16384; r[8]=1;
    if(user(0x24a1ea07,256,128,41) || p.load(260)!=2) return 1;
    auto stack=p.threads.other.at(2).stack;
    if(!user(0x4f7172c9,stack) || user(0x4f7172c9,stack+65536)) return 13;
    if(user(0x2f85c0ef,512,384) || user(0xda0eb71a,600,512,384)) return 2;
    if(user(0x1573dc3f,512) || user(0x2a6d9d51,600)) return 3;
    p.threads.schedule(p);
    if(p.id!=2 || !r[13] || r[2]!=4096 || p.load(512)!=UINT32_MAX) return 4;
    if(user(0xaeb78725,512) || user(0xaeb78725,512)!=0x8001000a ||
       user(0xef87a695,600) || user(0x1bc200f4,512)) return 5;
    r[3]=41;
    p.threads.schedule(p);
    if(p.id!=1 || p.load(512)!=1 || r[13]) return 6;
    if(user(0xaeb78725,512)!=0x8001000a || p.threads.reschedule) return 15;
    if(user(0x1bc200f4,512) || user(0x1c9a942c,600)) return 7;
    if(user(0x13b1aada,2,768)) return 8;
    p.store(0,0x39600003); p.store(4,0x44000002);
    if(nova::execute(p,8)!=0 || p.load(772)!=42 || !p.threads.other.empty()) return 9;
    if(p.pages.available()!=before) return 10;
    if(user(0x4f7172c9,stack)) return 14;
    if(user(0xda0eb71a,600,512,384) || user(0x1573dc3f,512) || user(0x2a6d9d51,600,10)) return 11;
    p.threads.schedule(p);
    if(r[3]!=0x8001000b || p.load(512)!=1) return 12;
    p.store(512,2);
    if(user(0x1573dc3f,512) || !p.threads.reschedule) return 55;
    p.store(512,0);
    p.threads.schedule(p);
    if(p.mutex || p.deadline || r[3]!=0x80010005 || p.load(512)) return 56;
}
