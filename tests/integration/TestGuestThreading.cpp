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
    auto& scheduler=*p.sysutil.scheduler;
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
    if(call(0xca4c4600) || p.sysutil.scheduler) return 9;
}
