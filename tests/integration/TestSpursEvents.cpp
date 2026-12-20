#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace { constexpr unsigned flag=1024, mask=512; }
int main() {
    using namespace nova;
    Ppu p(32768);
    p.sysutil.scheduler=std::make_shared<SpursScheduler>();
    auto& g=p.sysutil.scheduler->groups[4096];
    g.address=4096;
    g.tasksets[8192]={};
    auto invoke=[&](uint32_t id,unsigned a=flag,unsigned b=0,unsigned c=0,unsigned d=0,unsigned e=0) {
        auto fn=resolve_hle("cellSpurs",id);
        if(!fn) throw std::runtime_error("missing event import");
        p.gpr[3]=a; p.gpr[4]=b; p.gpr[5]=c; p.gpr[6]=d; p.gpr[7]=e;
        fn(p);
        return p.gpr[3];
    };
    constexpr unsigned init=0x5ef96465,attach=0x87630976,detach=0x22aab31d,
        set=0xf5507729,clear=0x4ac7bae4,wait=0x373523d4,poll=0x6d2d9339;
    if(!invoke(init,0,0,flag) || !invoke(init,4096,0,flag+1) ||
       !invoke(init,4096,0,flag,0,4) || !invoke(init,4096,0,4096) || !g.events.empty()) return 1;
    if(invoke(init,4096,0,flag,0,3) || invoke(0x890f9e5a,flag,mask) || p.load(mask)!=3 ||
       invoke(0x4d1e9373,flag,mask) || p.load(mask)!=0) return 2;
    p.store(mask,0x000300ff);
    if(!invoke(wait,flag,mask) || invoke(poll,flag,mask)!=0x8041090a || p.load(mask)!=0x000300ff) return 3;
    if(invoke(set,flag,5) || !invoke(poll,flag,mask) || invoke(poll,flag,mask,1) ||
       p.load(mask)!=0x000100ff || p.load(flag)!=0x00040000) return 4;
    if(invoke(clear,flag,4) || p.load(flag) || invoke(attach) || !invoke(attach)) return 5;
    // A blocked caller must not resume until a second guest satisfies the full mask.
    p.threads.other[2].id=2;
    p.store(mask,0x000300ff);
    if(invoke(wait,flag,mask) || !p.threads.reschedule) return 6;
    p.threads.schedule(p);
    if(p.id!=2 || !invoke(detach) || !invoke(init,4096,0,flag,1,3)) return 7;
    if(invoke(set,flag,1)) return 8;
    p.threads.schedule(p);
    if(p.id!=2 || invoke(set,flag,2)) return 9;
    p.threads.schedule(p);
    if(p.id!=1 || p.load(mask)!=0x000300ff || p.load(flag) || invoke(detach)) return 10;
    // Manual clear and signals written directly into the shared guest flag.
    if(invoke(init,0,8192,flag,1,1) || invoke(0x947efb0b,flag,600) ||
       p.load(600)!=8192 || !invoke(set,flag,1) || invoke(attach)) return 11;
    p.store(mask,0x80000000);
    if(invoke(wait,flag,mask)) return 12;
    p.threads.schedule(p);
    if(p.id!=2) return 13;
    p.store(flag,0x80015555);
    p.threads.schedule(p);
    if(p.id!=1 || p.load(flag)!=0x80015555 || invoke(clear,flag,0x8000) ||
       p.load(flag)!=0x00015555 || invoke(detach)) return 14;
    if(invoke(0x1ebcf459,8192) || !g.events.empty()) return 15;
    // Exhaust a four-bit subset including the high bit. Verify the return value,
    // selected mask, untouched neighbouring halfwords and any consumed bits.
    auto bits=[](unsigned v){return (v&7)|((v&8)<<12);};
    for(unsigned manual:{0,1}) for(unsigned any:{0,1}) {
        if(invoke(init,4096,0,flag,manual,3)) return 19;
        for(unsigned i=0;i<16;++i) for(unsigned j=1;j<16;++j) {
            const auto signal=bits(i),request=bits(j);
            const auto matched=signal&request;
            const bool ready=any?matched!=0:matched==request;
            p.store(flag,(signal<<16)|0x1234);
            p.store(mask,(request<<16)|0xabcd);
            if(invoke(poll,flag,mask,any)!=(ready?0u:0x8041090au)) return 20;
            const auto remaining=ready && !manual ? signal&~matched : signal;
            if(p.load(mask)!=(((ready?matched:request)<<16)|0xabcd) ||
               p.load(flag)!=((remaining<<16)|0x1234)) return 21;
        }
    }
    if(!invoke(poll,flag,mask+1,0) || !invoke(poll,flag,flag,1) ||
       !invoke(poll,flag,mask,2) || !invoke(poll,flag,0,1)) return 22;
    p.store(mask,0x80000000);
    if(invoke(init,4096,0,flag,0,1) || invoke(attach) || invoke(wait,flag,mask)) return 16;
    p.threads.other.clear();
    g.workers.resize(1);
    auto& worker=g.workers.front();
    worker.running=true;
    p.sysutil.scheduler->active=true;
    unsigned budget=1;
    try { p.threads.schedule(p,&budget); return 17; }
    catch(const std::runtime_error& e) {
        if(!std::string_view(e.what()).contains("budget")) return 18;
    }
}
