#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

int main() {
    nova::Ppu p(32768);
    p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& group=p.sysutil.scheduler->groups[4096];
    group.address=4096;
    group.tasksets[8192]={};
    auto call=[&](uint32_t id,unsigned a,unsigned b=0,unsigned c=0,unsigned d=0,unsigned e=0,unsigned f=0) {
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;p.gpr[7]=e;p.gpr[8]=f;
        auto fn=nova::resolve_hle("cellSpurs",id);
        if(!fn) throw std::runtime_error("missing queue function");
        fn(p);
        return p.gpr[3];
    };
    constexpr unsigned init=0x011ee38b,attach=0x1656d49f,detach=0x73e06f91,
        push=0x8a85674d,pop=0x35dae22b,q=1024,data=1152,src=2048,dst=2176;
    if(!call(init,4097,q,q,32,12,3) || !call(init,4097,q,data,32,0,3) ||
       !call(init,4097,q+1,data,32,12,3) || !group.queues.empty()) return 1;
    if(call(init,4097,q,data,32,12,3) || p.load(q+16)!=32 || p.load(q+20)!=12) return 2;
    if(call(attach,q) || !call(attach,q) || !call(init,4097,q,data,32,12,3)) return 3;
    for(unsigned n=0;n<10;++n) {
        for(unsigned i=0;i<12;++i) {
            p.store(src,n*12+i);p.store(src+28,~i);
            if(call(push,q,src,3)) return 4;
        }
        if(!call(push,q,src)) return 5;
        for(unsigned i=0;i<12;++i)
            if(call(pop,q,dst) || p.load(dst)!=n*12+i || p.load(dst+28)!=~i) return 6;
        if(!call(pop,q,dst)) return 7;
    }
    p.threads.other[2].id=2;
    if(!call(push,q,src,4) || call(pop,q,dst,3) || !p.threads.reschedule) return 8;
    p.threads.schedule(p);
    if(p.id!=2 || !call(detach,q)) return 9;
    p.store(src,0x11223344);
    if(call(push,q,src)) return 10;
    p.threads.schedule(p);
    if(p.id!=1 || p.load(dst)!=0x11223344 || call(detach,q) || !call(detach,q)) return 11;
    if(call(init,8192,q,data,16,2,2) || call(0xb792ca1a,q,src) || p.load(src)!=8192 ||
       !call(pop,q,dst) || call(push,q,src) || call(0x1ebcf459,8192) || !group.queues.empty()) return 12;
}
