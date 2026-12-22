#include "hle/HLEModule.hpp"
#include "kernel/LV2Kernel.hpp"
#include <iostream>

namespace {
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
}
int main() try {
    nova::Ppu p(4u<<20);
    p.pages.clear();p.pages.map(0,65536,7);
    const auto integer=nova::resolve_hle("cellGame",0xb7a45caf);
    const auto text=nova::resolve_hle("cellGame",0x3a5d726a);
    check(integer && text,"parameter imports absent");
    // Reserve and map a normal 1 MiB guest object through the same LV2 services guests use.
    nova::Lv2 k;
    auto& r=p.gpr;
    r[11]=330;r[3]=0x10000000;r[4]=0x400;r[5]=0;r[6]=96;k.dispatch(p);
    check(!r[3],"reserve virtual region");
    const auto base=p.load(96);
    r[3]=1<<20;r[4]=0x400;r[5]=100;nova::resolve_hle("sysPrxForUser",0xb257540b)(p);
    check(!r[3],"allocate backing");
    r[3]=base;r[4]=p.load(100);r[5]=0x40000;nova::resolve_hle("sysPrxForUser",0xdc578057)(p);
    check(!r[3],"map region");
    const auto last=base+(1<<20)-4u;
    auto call=[&](auto f,unsigned id,unsigned address,unsigned length=0) {
        r[3]=id;r[4]=address;r[5]=length;f(p);return r[3];
    };
    p.sysutil.metadata.resolution=0x01020304;p.sysutil.metadata.content_version="abc";
    p.store(last-4,0xa5b6c7d8);p.store(last,0x11111111);
    check(!call(integer,103,last) && p.load(last)==0x01020304,"big-endian output in mapped memory");
    check(!call(text,101,last,4) && p.load(last)==0x61626300,"exact-fit mapped string");
    for(const auto bad:{0u,last+1,base+(1u<<20),0xe0000000u}) {
        check(call(integer,103,bad) && call(text,101,bad,16),"invalid output accepted");
    }
    check(call(text,101,last,3) && call(integer,104,last),"short string or missing integer accepted");
    check(p.load(last)==0x61626300 && p.load(last-4)==0xa5b6c7d8,"invalid query modified memory");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
