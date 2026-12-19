#include "hle/HLEModule.hpp"
#include "rsx/fifo/FIFOParser.hpp"
int main() {
    constexpr auto page=nova::rsx::IoMap::page;
    nova::Ppu cpu(5*page);
    auto& r=cpu.gpr;
    auto call=[&](unsigned nid,unsigned a,unsigned b=0,unsigned c=0) {
        r[3]=a; r[4]=b; r[5]=c;
        nova::resolve_hle("cellGcmSys",nid)(cpu);
        return r[3];
    };
    r[3]=16;
    nova::resolve_hle("cellSysmodule",0x32267a31)(cpu);
    if(r[3] || call(0x63441cb4,page,page,page)) return 1;
    if(!call(0x63441cb4,page,0,page) || !call(0x63441cb4,0,page,page)) return 2;
    if(call(0xa114ec67,2*page,page,32) || cpu.load(32)!=0) return 3;
    if(call(0x21ac3697,2*page+44,36) || cpu.load(36)!=44) return 4;
    if(call(0x2a6fba9c,44,40) || cpu.load(40)!=2*page+44) return 5;
    if(call(0xdb23e867,0) || !call(0x2a6fba9c,44,40)) return 6;
    if(!call(0xa114ec67,page*3,page,page*5-2) || call(0xa114ec67,page*3,page,32)) return 7;
    cpu.store(0,0x41d90); cpu.store(4,0x12345678);
    cpu.store(8,0x40081d94); cpu.store(12,0x20); cpu.store(16,0x80);
    nova::rsx::State state;
    unsigned result=0;
    auto clear=[&](unsigned color,unsigned mask){result=(result&~mask)|(color&mask);};
    nova::rsx::drain(cpu,0,8,state,clear);
    nova::rsx::drain(cpu,8,20,state,clear);
    if(result!=0x12005600) return 8;
}
