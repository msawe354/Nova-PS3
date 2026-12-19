#include "hle/HLEModule.hpp"
#include "timing/Timebase.hpp"
int main() {
    nova::Ppu p(4*65536);
    p.pages.clear();
    p.pages.map(0,65536,7);
    auto invoke=[&](unsigned id) {
        auto fn=nova::resolve_hle("sysPrxForUser",id);
        if(!fn) throw std::runtime_error("unknown NID");
        fn(p);
        return p.gpr[3];
    };
    p.tls={512,4,32,0};
    p.store(512,0x10203040);
    invoke(0x744680a2);
    auto base=p.gpr[13]-0x7000;
    if(p.load(base)!=0x10203040 || p.load(base+4)!=0) return 1;
    p.store(base+4,1);
    invoke(0x744680a2);
    if(p.load(base+4)!=1) return 2;
    p.store(772,16);
    p.gpr[4]=768;
    auto lock=[&](unsigned id){ p.gpr[3]=1024; return invoke(id); };
    if(lock(0x2f85c0ef) || lock(0x1573dc3f) || lock(0x1573dc3f)) return 3;
    if(!lock(0xc3476d0c) || p.load(1036)!=1) return 4;
    if(lock(0x1bc200f4) || lock(0x1bc200f4) || lock(0xc3476d0c)) return 5;
    auto start=nova::timebase();
    p.store(0,0x7c6c42e6);
    p.step();
    if(p.gpr[3]<start || p.gpr[3]>nova::timebase()) return 6;
    auto load=nova::resolve_hle("cellSysmodule",0x32267a31);
    auto reg=nova::resolve_hle("cellSysutil",0x9d98afa0);
    auto poll=nova::resolve_hle("cellSysutil",0x189a74da);
    p.gpr[3]=0x15;
    load(p);
    if(p.gpr[3] || !p.sysutil.loaded) return 7;
    p.store(128,192);
    p.store(132,512);
    p.gpr[4]=128; p.gpr[5]=5;
    reg(p);
    p.sysutil.pending.push_back({1,2});
    poll(p);
    if(p.pc!=192 || p.gpr[2]!=512 || p.gpr[3]!=1 || p.gpr[4]!=2 || p.gpr[5]!=5) return 8;
    poll(p);
    if(!p.sysutil.pending.empty() || p.gpr[3]) return 9;
}
