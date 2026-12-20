#include "hle/HLEModule.hpp"
#include "kernel/LV2Kernel.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

int main() {
    nova::Ppu p(16384);
    auto& r=p.gpr;
    r[3]=10;
    nova::resolve_hle("cellSysmodule",0x32267a31)(p);
    r[3]=512; r[4]=1; r[5]=0; r[6]=2; r[7]=100; r[8]=1001; r[9]=1;
    nova::resolve_hle("cellSpurs",0x95180230)(p);
    if(r[3]) return 1;
    auto call=[&](uint32_t id,unsigned arg=0,unsigned other=0) {
        r[3]=4096; r[4]=arg; r[5]=other;
        nova::resolve_hle("cellSpurs",id)(p);
        return r[3];
    };
    if(call(0xaa6269a8,512) || !call(0xaa6269a8,512)) return 2;
    if(call(0xc56defb5,128) || p.load(128)!=2 || call(0x6c960f6d,256,128)) return 3;
    if(p.load(256)==p.load(260)) return 4;
    if(call(0x1f402f8f,1024) || p.load(1024)!=2 || p.load(1028)!=100 ||
       p.load(1032)!=1001 || p.load(1064)!=p.load(256)) return 10;
    r[3]=1536; r[4]=0;
    nova::resolve_hle("cellSpurs",0xc2acdf43)(p);
    if(r[3] || call(0x4a6465e3,8192,1536) || !call(0x4a6465e3,8192,1536) ||
       !call(0xca4c4600)) return 11;
    r[3]=8192;
    nova::resolve_hle("cellSpurs",0x1ebcf459)(p);
    if(r[3]) return 12;
    auto& scheduler=*p.sysutil.scheduler;
    auto legacy=[&](unsigned contention) {
        r[3]=1536; r[4]=1; r[5]=0x310000; r[6]=0x1122334455667788ull;
        r[7]=1800; r[8]=contention;
        nova::resolve_hle("cellSpurs",0x16394a4e)(p);
        return r[3];
    };
    p.store(1800,0x10000000);
    if(!legacy(1) || p.load(1536)) return 22;
    p.store(1800,0x01030000);
    if(!legacy(9) || legacy(2) || !call(0x4a6465e3,8192,1536)) return 23;
    p.store(1816,0x50505500);
    r[3]=1536; r[4]=1816;
    nova::resolve_hle("cellSpurs",0x652b70e2)(p);
    if(r[3] || call(0xc10931cb,8192,1536)) return 26;
    p.store(1816,0);
    const auto& ts=scheduler.groups.at(4096).tasksets.at(8192);
    if(ts.name!="PPU" || ts.argument!=0x1122334455667788ull ||
       ts.priorities[1]!=3 || ts.contention!=2) return 24;
    r[3]=8192;
    nova::resolve_hle("cellSpurs",0x1ebcf459)(p);
    if(r[3]) return 25;
    auto* w=scheduler.find(p.load(256));
    if(!w) return 5;
    p.store(0,(0xdu<<21)|(29<<7)|3);
    p.store(4,(0xc0u<<21)|(3<<14)|(3<<7)|4);
    w->spu.transfer(nova::Spu::Dma::Get,p,0,0,16);
    scheduler.start(*w,0);
    scheduler.tick();
    if(!w->spu.waiting || !call(0xca4c4600)) return 6;
    r[11]=190; r[3]=w->id; r[4]=21;
    nova::Lv2{}.dispatch(p);
    if(r[3]) return 7;
    for(unsigned i=0;i<3;i++) scheduler.tick();
    if(w->spu.reg[4][0]!=42 || scheduler.active) return 8;
    p.store(2048,(0xc0u<<21)|(4<<14)|(4<<7)|5);
    p.store(2052,0);
    p.store(2304,0x01010000);
    p.store(2308,0);
    r[1]=3072;
    p.store(3072+116,2);
    r[3]=2560; r[4]=1; r[5]=0; r[6]=2048; r[7]=16;
    r[8]=21; r[9]=2304; r[10]=1;
    nova::resolve_hle("cellSpurs",0xefeb2679)(p);
    if(r[3]) return 13;
    p.store(2700,0x41424300);
    r[3]=2560; r[4]=2700; r[5]=0;
    nova::resolve_hle("cellSpurs",0x4a5eab63)(p);
    if(r[3] || call(0xc0158d8b,2400,2560)) return 18;
    auto job=p.load(2400);
    if(scheduler.groups.at(4096).workloads.at(job).class_name!="ABC") return 19;
    if(call(0xc765b995,2840) || p.load(p.load(2840))!=UINT32_MAX ||
       call(0xa73bf47e,job,1) || !call(0xa73bf47e,job,1)) return 22;
    p.store(2864,0x10000000);
    if(!call(0x80a29e27,job,2864) || call(0x80a29e27,job,2304)) return 23;
    p.store(p.load(2840),0);
    scheduler.tick(&p);
    if(!scheduler.active || p.load(p.load(2840))!=UINT32_MAX || call(0xa73bf47e,job,0)) return 24;
    scheduler.tick(&p); scheduler.tick(&p);
    if(call(0xf843818d,job,2) || !scheduler.active) return 14;
    if(w->spu.word(0x1c4)!=4096 || scheduler.groups.at(4096).workers[1].spu.word(0x1c8)!=1) return 21;
    scheduler.tick(); scheduler.tick();
    if(scheduler.active) return 15;
    for(auto& worker:scheduler.groups.at(4096).workers)
        if(worker.spu.reg[5][1]!=42) return 16;
    if(call(0x182d9890,job,2) || scheduler.groups.at(4096).workloads.at(job).running!=2) return 20;
    scheduler.tick(); scheduler.tick();
    if(!call(0x57e4dec3,job) || !call(0x5fd43fe4,job) || call(0x98d5b343,job) ||
        call(0x5fd43fe4,job) || call(0x57e4dec3,job)) return 17;
    if(call(0xca4c4600) || p.sysutil.scheduler) return 9;
}
