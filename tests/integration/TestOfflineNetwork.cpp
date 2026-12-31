#include "hle/HLEModule.hpp"
#include <iostream>

int main()try{
    using U=uint32_t;constexpr U unit=65536,param=0x1000,va=0x30000000;
    nova::Ppu p(6*unit);
    p.vm.mappings={{va,1},{va+unit,2}};
    for(U i=0;i<2;i++)p.vm.objects[i+1]={i?unit:3*unit,unit,unit,va+i*unit,false};
    auto call=[&](const char* mod,U nid,uint64_t a=0){
        auto fn=nova::resolve_hle(mod,nid);if(!fn)throw std::runtime_error("import missing");
        p.gpr[3]=a;fn(p);return p.gpr[3];
    };
    auto ck=[](bool x,const char* msg){if(!x)throw std::runtime_error(msg);};
    auto net=[&](U n,uint64_t a=0){return call("sys_net",n,a);};
    auto sys=[&](U n){return call("cellSysmodule",n);};
    constexpr U init=0x139a9e9b,fini=0xb68d5625,e=0x6005cde1,h=0xc9157d30;
    for(U unsupported:{0x9c056962u,0x64f66d35u})
        ck(!nova::resolve_hle("sys_net",unsupported),"unexpected socket support");
    p.store(param,va);p.store(param+4,2*unit);p.store(param+8,0);
    ck(net(init,param) && !net(e) && !net(h),"inactive network accepted resources");
    ck(!sys(0x32267a31),"NET module load failed");
    p.vm.objects.at(2).read_only=true;
    auto a=p.reservations.reserve(3*unit,p.memory),b=p.reservations.reserve(unit,p.memory);
    ck(net(init,param) && !p.sysutil.net.pool && a->valid && b->valid,"partial read-only pool accepted or altered");
    p.vm.objects.at(2).read_only=false;
    ck(net(init,UINT64_MAX-3) && net(init,param+1) && !p.sysutil.net.pool,"bad params changed state");
    ck(!net(init,param) && p.sysutil.net.pool==va && p.sysutil.net.bytes==2*unit && a->valid && b->valid,
       "sparse pool not retained intact");
    p.store(va+16,0x5a5a5a5a);p.store(va+2*unit-4,0xf00df00d);
    U e1=net(e),h1=net(h);ck(e1 && h1!=e1,"missing first error context");p.store(e1,14);p.store(h1,8);
    p.threads.other[2].id=2;p.threads.schedule(p);ck(p.id==2,"did not select child");
    U e2=net(e),h2=net(h);
    ck(e2 && e2!=e1 && e2!=h1 && h2!=h1 && h2!=e1 && h2!=e2 && !p.load(e2) && !p.load(h2),
       "thread error locations alias or retain stale data");
    p.store(e2,50);p.store(h2,2);p.threads.schedule(p);
    ck(p.id==1 && net(e)==e1 && net(h)==h1 && p.load(e1)==14 && p.load(h1)==8,"first thread's errors lost");
    for(U lookup:{0x71f4c717u,0xf7ac8941u}) {
        p.store(net(h),0);
        ck(!net(lookup,param) && p.load(net(h))==2,"offline lookup must return null and TRY_AGAIN");
    }
    p.vm.objects.at(1).read_only=true;
    ck(!net(e) && !net(h),"returned inaccessible error words");p.vm.objects.at(1).read_only=false;
    ck(p.load(va+16)==0x5a5a5a5a && p.load(va+2*unit-4)==0xf00df00d && !net(fini),
       "caller data overwritten or finalize failed");
    ck(!p.sysutil.net.pool && p.sysutil.net.owners.empty() && !net(e) &&
       !sys(0x112a5ee9) && !p.sysutil.net.loaded &&
       p.load(va+16)==0x5a5a5a5a,"finalize retained server state or freed guest mapping");
    std::cout<<"offline net: discontiguous work pool, read-only rejection, two PPUs and finalization verified\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
