#include "kernel/LV2Kernel.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

int main(int argc,char** argv){
    const bool terminate=argc==2 && std::string_view(argv[1])=="--terminate";
    if(argc>1 && !terminate)return 9;
    nova::Ppu p(65536);nova::Lv2 lv2;
    auto& s=*(p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>());
    using S=nova::SpursScheduler::DirectGroup::State;
    auto& a=s.direct[11];auto& b=s.direct[12];
    auto build=[](auto& g,unsigned value){
        g.state=S::running;g.threads.resize(1);auto& t=g.threads.front().emplace();
        auto& w=t.worker;w.running=true;w.id=value;
        w.spu.reg[5][0]=value;
        auto put=[&](unsigned at,uint32_t v){for(unsigned i=0;i<4;i++)w.spu.ls.at(at+i)=uint8_t(v>>(24-8*i));};
        put(0,(0x10du<<21)|(28u<<7)|5);put(4,0x102); // write exit status, then terminate
    };
    build(a,42);build(b,11);s.active=true;
    auto call=[&](unsigned n,unsigned id,unsigned src=0,unsigned dst=0){
        p.gpr[11]=n;p.gpr[3]=id;p.gpr[4]=src;p.gpr[5]=dst;lv2.dispatch(p);return p.gpr[3];};
    if(call(174,11) || a.state!=S::suspended)return 1;
    p.store(0x100,99);p.store(0x104,99);
    if(call(178,11,0x100,0x104) || !a.joiner || !p.threads.reschedule)return 2;
    // A different PPU can run while the joiner is parked on a suspended group.
    p.threads.other[2].id=2;p.threads.schedule(p);
    if(p.id!=2)return 3;
    s.tick(&p,32);
    if(a.threads.front()->worker.spu.pc || a.threads.front()->exit_status || s.active ||
       b.state!=S::ended || b.threads.front()->exit_status!=11 || p.load(0x100)!=99)return 4;
    if(terminate){
        if(call(177,11,0x87654321) || !p.threads.reschedule || a.state!=S::ended)return 7;
        p.threads.schedule(p);
        if(p.id!=1 || a.state!=S::joined || a.threads.front()->exit_status ||
           p.load(0x100)!=4 || p.load(0x104)!=0x87654321 || b.threads.front()->exit_status!=11)return 8;
        std::cout<<"external termination delivered cause=4 and the caller's status to the waiting PPU\n";
        return 0;
    }
    if(call(171,11)!=0x8001000a || call(175,11) || !s.active || call(175,11)==0)return 5;
    s.tick(&p,32);p.threads.schedule(p);
    if(p.id!=1 || a.state!=S::joined || a.threads.front()->exit_status!=42 ||
       p.load(0x100)!=2 || p.load(0x104)!=0)return 6;
    std::cout<<"suspended group's join held, peer group completed, second PPU resumed original state\n";
}
