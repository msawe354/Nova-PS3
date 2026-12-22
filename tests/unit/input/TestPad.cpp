#include "core/Emulator.hpp"
#include "hle/input/PadInput.hpp"
#include <iostream>

namespace {
void check(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}
constexpr unsigned init=0x1cf98800,end=0x4d9b75d5,info=0xa703a51d,data=0x8b72cda1;
constexpr unsigned legacy=0x3aaad464,old_out=0x600,old_status=12+127*4;
constexpr unsigned cap=0xdbf4c59c,press=0xf83f8182,act=0xf65544ee;
constexpr unsigned clear=0x0d5f2c14,port_setting=0x578e3c98;
constexpr unsigned info_out=0x300,data_out=0x200,cap_out=0x400;
}
int main() try {
    nova::Ppu p(4096);
    auto call=[&](unsigned id,unsigned a=0,unsigned b=0) {
        p.gpr[3]=a;p.gpr[4]=b;
        auto fn=nova::resolve_hle("sys_io",id);
        check(fn!=nullptr,"unresolved cellPad interface");
        fn(p);
        return p.gpr[3];
    };
    bool connected=false;
    unsigned polls=0;
    nova::PadSample host;
    nova::set_pad_sampler(p,[&](unsigned port,nova::PadSample& result) {
        ++polls;
        if(!connected || port!=0) return false;
        result=host;
        return true;
    });
    check(nova::pad_axis(0,false)==128 && nova::pad_axis(0,true)==128 &&
          nova::pad_axis(-32768,false)==0 && nova::pad_axis(-32768,true)==255 &&
          nova::pad_axis(32767,false)==255 && nova::pad_axis(32767,true)==0,"host stick conversion");
    check(call(legacy,old_out)==0x80121104 && call(info,info_out)==0x80121104 && !call(init,2),"pad init errors");
    check(call(info,3)==0x80121102 && polls==0,"invalid info request sampled host devices");
    constexpr unsigned short_out=4096-644;
    p.store(short_out,0xabcd1234);
    check(call(legacy,short_out)==0x80121102 && p.load(short_out)==0xabcd1234 &&
          call(legacy,1)==0x80121102 && polls==0,"short or unaligned legacy output sampled or wrote");
    check(!call(info,info_out) && p.load(info_out)==2 && !p.load(info_out+4) &&
          !p.load(info_out+12) && call(data,0,data_out)==0x80121107,"disconnected port");
    check(!call(legacy,old_out) && p.load(old_out)==2 && !p.load(old_out+4) && !p.memory[old_out+old_status],
          "legacy disconnected status");
    std::fill_n(p.memory.data()+old_out,649,0xcc);
    connected=true;host.vendor=0x1234;host.product=0x5678;
    check(!call(legacy,old_out) && p.load(old_out+4)==1 && p.memory[old_out+old_status]==1 &&
          !p.memory[old_out+old_status+1] && p.load(old_out+12)==0x12340000 &&
          p.memory[old_out+266]==0x56 && p.memory[old_out+267]==0x78 &&
          !p.memory[old_out+646] && !p.memory[old_out+647] && p.memory[old_out+648]==0xcc,
          "legacy discovery, big-endian identity, zero tail or canary");
    check(!call(info,info_out) && p.load(info_out+4)==1 && p.load(info_out+12)==3 &&
          p.load(info_out+68)==3,"first connection record");
    check(!call(info,info_out) && p.load(info_out+12)==1,"assignment change was not consumed");
    check(!call(data,0,data_out) && p.load(data_out)==8 && p.load(data_out+4)==0x74 &&
          !p.load(data_out+8) && p.load(data_out+12)==0x00800080,"initial neutral report");
    check(!call(data,0,data_out) && !p.load(data_out),"unchanged data should not invent an event");

    host.d1=0x40;host.d2=0x40;host.lx=17;host.ry=210;host.lt=117;host.rt=183;
    // A real guest PPU invocation observes buttons as reported by the HLE
    // import; no callback reads, resets or mutates the guest buffer directly.
    nova::HybridModuleManager modules;
    modules.bind(0x100,"sys_io",data);modules.bind(0x110,"sys_io",legacy);
    p.store(0x100,0x4e800020);p.store(0x110,0x4e800020);
    p.store(0x040,0x38600000|old_out);          // li r3,padInfo
    p.store(0x044,0x480000cd);                 // bl ioPadGetInfo
    p.store(0x048,0x88600000|(old_out+old_status)); // lbz r3,status[0]
    p.store(0x04c,0x2c030001);                 // cmpwi r3,1
    p.store(0x050,0x4082001c);                 // bne absent
    p.store(0x054,0x38600000);                 // li r3,0
    p.store(0x058,0x38800000|data_out);        // li r4,report
    p.store(0x05c,0x480000a5);                 // bl ioPadGetData
    p.store(0x060,0x80600000|(data_out+8));    // lwz r3,report digital words
    p.store(0x064,0x39600003);p.store(0x068,0x44000002); // process exit
    p.store(0x06c,0x38600009);p.store(0x070,0x39600003);p.store(0x074,0x44000002);
    p.pc=0x040;
    check(nova::execute(p,20,&modules)==0x00400040 &&
          p.load(data_out+12)==0x008000d2 && p.load(data_out+16)==0x00110080,
          "guest did not observe Down/Cross or analog axes");
    check(!call(data,0,data_out) && !p.load(data_out),"identical button sample regenerated");
    connected=false;p.pc=0x040;
    check(nova::execute(p,20,&modules)==9 && !p.memory[old_out+old_status] &&
          !p.load(old_out+12) && !p.memory[old_out+266] && !p.memory[old_out+267],
          "guest attempted to read disconnected port or kept USB IDs");
    check(!call(info,info_out) && !p.load(info_out+4) && p.load(info_out+12)==2 &&
          call(data,0,data_out)==0x80121107,"disconnect not reported");
    connected=true;
    check(!call(data,0,data_out) && p.load(data_out)==8 && p.load(data_out+8)==0x00400040,
          "reconnecting with same held buttons lost first report");
    check(!call(info,info_out) && p.load(info_out+12)==3,"data-first connection lost assignment flag");

    check(!call(press,0,1) && !call(data,0,data_out) && p.load(data_out)==20 &&
          p.load(data_out+4)==0x7a && p.load(data_out+24)==0x000000ff &&
          p.load(data_out+32)==0x00ff0000 && p.load(data_out+40)==0x007500b7,
          "pressure mode wrong length, button order or trigger pressure");
    // ioPadGetData change-only reports: PSL1GHT, ppu/include/io/pad.h
    // Revision 8dbf1bf917e7. Original synthetic input.
    // Reapplying the current format is not input, even through its other API.
    // ClearBuf is the explicit way to request a fresh report with no input change.
    check(!call(press,0,1) && !call(data,0,data_out) && !p.load(data_out),
          "repeated pressure mode fabricated input");
    check(!call(port_setting,0,2) && !call(data,0,data_out) && !p.load(data_out),
          "equivalent port setting fabricated input");
    check(!call(clear,0) && !call(data,0,data_out) && p.load(data_out)==20 &&
          !call(data,0,data_out) && !p.load(data_out),"clear did not refresh exactly once");
    host.rt=184;
    check(!call(port_setting,0,2) && !call(data,0,data_out) && p.load(data_out)==20 &&
          p.load(data_out+40)==0x007500b8,"unchanged setting masked real trigger motion");
    p.store(cap_out+124,0xcccccccc);
    check(!call(cap,0,cap_out) && p.load(cap_out)==3 && !p.load(cap_out+124) &&
          call(act,0,cap_out)==0x80121108,"capability or unsupported actuator report");
    p.store(4080,0x5a5a5a5a);
    check(call(data,0,4080)==0x80121102 && p.load(4080)==0x5a5a5a5a,
          "short guest data buffer was written");
    check(!call(press,0,0) && !call(data,0,data_out) && p.load(data_out)==8,
          "disabling pressure mode did not refresh report");
    check(!call(port_setting,0,0) && !call(data,0,data_out) && !p.load(data_out),
          "unchanged digital mode fabricated input");
    check(!call(port_setting,0,2) && !call(data,0,data_out) && p.load(data_out)==20 &&
          !call(press,0,1) && !call(data,0,data_out) && !p.load(data_out),
          "port setting transition did not refresh exactly once");
    check(!call(end) && !call(init,1) && !call(info,info_out) && p.load(info_out+12)==3 &&
          !call(data,0,data_out) && p.load(data_out)==8,"pad lifecycle leaked old samples");
    // Split the legacy report across two adjacent guest mappings whose physical
    // pages are not neighbors. A read-only tail must not consume any input.
    nova::Ppu alias(0x40000);
    alias.vm.objects[1]={0x20000,0x10000,0x10000,1,false};
    alias.vm.objects[2]={0x00000,0x10000,0x10000,1,true};
    alias.vm.mappings[0x30000000]=1;alias.vm.mappings[0x30010000]=2;
    alias.sysutil.ports=1;unsigned alias_polls=0;
    nova::set_pad_sampler(alias,[&](unsigned,nova::PadSample& v){++alias_polls;v.vendor=0x9876;return true;});
    auto invoke=[&](){alias.gpr[3]=0x3000fff0;nova::resolve_hle("sys_io",legacy)(alias);return alias.gpr[3];};
    alias.store(0x2fff0,0x55555555);alias.store(0,0xcccccccc);
    auto first=alias.reservations.reserve(0x2fff0,alias.memory);
    auto last=alias.reservations.reserve(0,alias.memory);
    check(invoke()==0x80121102 && alias_polls==0 && alias.load(0x2fff0)==0x55555555 &&
          alias.load(0)==0xcccccccc && first->valid && last->valid,"invalid split Info changed guest or sampled");
    alias.vm.objects[2].read_only=false;
    check(!invoke() && alias_polls==1 && alias.load(0x2fff0)==1 && alias.memory[0x2fffc]==0x98 &&
          alias.memory[0x2fffd]==0x76 && alias.memory[old_status-16]==1 &&
          !first->valid && !last->valid,"split Info did not update both mappings/reservations");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
