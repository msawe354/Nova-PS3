#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

int main() {
    nova::Ppu p(65536);
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& s=*p.sysutil.scheduler;
    auto& group=s.groups[4096];
    group.address=4096;
    group.workers.resize(2);
    auto& set=group.tasksets[8192];
    set.priorities[0]=1;
    set.priorities[1]=4;
    set.contention=1;
    auto call=[&](uint32_t id,uint32_t a,uint32_t b=0,uint32_t c=0,uint32_t d=0,uint32_t e=0) {
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;p.gpr[7]=e;
        nova::resolve_hle("cellSpurs",id)(p);
        return p.gpr[3];
    };
    constexpr unsigned elf=16384,ts=8192,create=0xe14ca62d,join=0xa7a94892,poll=0x838fa4f0;
    constexpr unsigned init=0x7fdf4fef,barrier=12288;
    p.store(barrier,0x12345678);
    if(call(init,ts,0,2)!=0x80410911 || call(init,ts,barrier+1,2)!=0x80410910 ||
       !call(init,ts,barrier,0) || !call(init,ts,barrier,129) || !call(init,ts,ts,2) ||
       !call(init,ts+128,barrier,2) || p.load(barrier)!=0x12345678) return 19;
    p.store(barrier+124,0xffffffff);p.store(barrier+128,7);
    if(call(init,ts,barrier,2)) return 20;
    auto& spu=group.workers.front().spu;
    spu.transfer(nova::Spu::Dma::Get,p,barrier,0,128);
    if(spu.word(0)!=0x20002 || spu.word(12)!=ts || spu.word(124) || p.load(barrier+128)!=7) return 21;
    p.store(elf,0x7f454c46);p.store(elf+4,0x01020100);p.store(elf+16,0x00020017);
    p.store(elf+20,1);p.store(elf+24,0x3000);p.store(elf+28,52);
    p.store(elf+40,0x00340020);p.store(elf+44,0x10000);
    p.store(elf+52,1);p.store(elf+56,128);p.store(elf+60,0x3000);
    p.store(elf+68,8);p.store(elf+72,16);p.store(elf+76,5);
    p.store(elf+128,(0xc0u<<21)|(3<<14)|(3<<7)|3); // double r3
    p.store(elf+132,0);
    p.store(512,21);
    if(call(0x58d58fcf,ts,128) || p.load(128)!=4096 || call(0x8adadf65,256)) return 1;
    if(call(create,ts,128,elf,512,256) || !group.workers[1].running ||
        group.workers[1].spu.pc!=0x3000 || p.load(128)!=0) return 2;
    if(!call(poll,ts,0,192) || call(create,ts,132,elf,512,256) || p.load(132)!=1 ||
       group.workers[0].running) return 3;
    if(call(join,ts,0,192) || !p.threads.reschedule) return 4;
    unsigned budget=10;
    p.threads.schedule(p,&budget);
    if(p.load(192)!=42 || budget!=8 || !group.workers[1].running) return 5;
    auto& event=group.events[1024];
    event.taskset=ts;
    event.waiter=decltype(event.waiter)::value_type{2,768,1,false};
    s.tick(&p,32);
    if(group.workers[1].running || !event.waiter || call(poll,ts,1,192) ||
       p.load(192)!=42 || !call(join,ts,1,192)) return 6;
    group.events.clear();
    p.store(elf+72,4);
    try { call(create,ts,128,elf,512,256); return 7; } catch(const std::runtime_error&) {}
    if(!set.tasks.empty()) return 8;
    p.store(elf+72,16);
    // A long-running policy can occupy all idle grants. A task must be
    // dispatched even if no worker has stopped since the request.
    auto& job=group.workloads[0];
    job.priority[0]=1;job.priority[1]=1;job.maximum=2;job.idle_request=2;
    job.code={0x32,0,0,0}; // br 0, relative to the current instruction
    s.dispatch(group);
    auto& worker=group.workers[1];
    worker.spu.reg[12][0]=999;
    worker.spu.ls[77]=42;
    worker.spu.send(7);
    if(job.running!=2 || call(create,ts,128,elf,512,256) || !worker.suspended ||
       worker.taskset!=ts || !worker.spu.inbox.empty()) return 11;
    s.tick(&p);s.tick(&p);
    if(worker.suspended || !worker.running || worker.spu.pc!=0xa00 || worker.spu.reg[12][0]!=999 ||
       worker.spu.ls[77]!=42 || worker.spu.inbox.size()!=1 || worker.spu.inbox.front()!=7 ||
       job.running!=2 || call(poll,ts,0,192) || p.load(192)!=42) return 12;
    for(auto& w:group.workers) w.spu.ls[0xa00]=0;
    s.tick(&p);
    if(s.active || job.running) return 13;
    p.store(768+12,1);
    p.gpr[8]=768;p.gpr[9]=512;
    if(call(0xbeb600ac,ts,128,elf,32768,3072) ||
       worker.spu.word(0x2fb8)!=0x2e00 || worker.spu.word(0x2e9c)!=32768 ||
       worker.spu.word(0x2eac)!=1 || worker.spu.word(0x2ec4)!=s.task_service_pc) return 14;
    s.tick(&p);s.tick(&p);
    p.gpr[8]=0;
    p.gpr[9]=512;
    if(call(0xbeb600ac,ts,128,elf,0,0) || call(0xa789e631,ts) ||
       !call(create,ts,128,elf,512,256) || call(0x9f72add3,ts)) return 9;
    p.threads.schedule(p,&budget);
    if(group.tasksets.contains(ts)) return 10;
    s.pace_idle=true;
    job.idle_request=1;
    s.dispatch(group);
    auto& idle=group.workers[0];
    idle.idle_ticks=4096;
    idle.spu.ls[0xa00]=0;
    for(int i=0;i<7;i++) {
        s.tick(&p);
        if(!idle.running || !s.active) return 15;
    }
    s.tick(&p);
    if(idle.running || s.active) return 16;
    job.idle_request=1;
    s.dispatch(group);
    idle.idle_ticks=4096;idle.spu.ls[0xa00]=0;
    idle.spu.send(3);
    s.tick(&p);
    if(idle.running || s.active) return 17;
}
