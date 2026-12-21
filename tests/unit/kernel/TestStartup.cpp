#include "hle/HLEModule.hpp"
#include "timing/Timebase.hpp"
#include "hle/system/SysutilCallback.hpp"
int main() {
    nova::Ppu p(4*65536);
    for(auto id:{0x1cf98800u,0x4d9b75d5u,0x8b72cda1u,0xa703a51du}) {
        auto pad=nova::resolve_hle("sys_io",id);
        if(!pad || pad!=nova::resolve_hle("cellIo",id)) return 41;
    }
    if(nova::resolve_hle("sys_io",0xffffffff)) return 42;
    auto pad_init=nova::resolve_hle("sys_io",0x1cf98800);
    p.gpr[3]=8; pad_init(p);
    if(p.gpr[3]!=0x80121102 || p.sysutil.ports) return 43;
    p.gpr[3]=1; pad_init(p);
    if(p.gpr[3] || p.sysutil.ports!=1) return 44;
    for(auto nid:{0x0d5f2c14u,0x578e3c98u,0xf65544eeu}) {
        p.gpr[3]=7;
        nova::resolve_hle("sys_io",nid)(p);
        if(p.gpr[3]!=0x80121102) return 46;
    }
    p.gpr[3]=0;p.gpr[4]=4;
    nova::resolve_hle("sys_io",0x578e3c98)(p);
    if(p.gpr[3]!=0x80121102 || p.sysutil.pad_settings[0]) return 47;
    nova::resolve_hle("sys_io",0x4d9b75d5)(p);
    if(p.gpr[3] || p.sysutil.ports) return 45;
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
    p.gpr[1]=0xf000; p.gpr[4]=128; p.gpr[5]=5;
    reg(p);
    p.sysutil.pending.push_back({1,2});
    poll(p);
    if(p.pc!=192 || p.gpr[2]!=512 || p.gpr[3]!=1 || p.gpr[4]!=2 || p.gpr[5]!=5) return 8;
    if(p.lr!=nova::sysutil_return_pc) return 49;
    nova::resume_sysutil(p);
    if(!p.sysutil.pending.empty() || p.gpr[3]) return 9;
    auto module=[&](unsigned id){p.gpr[3]=id; load(p); return p.gpr[3];};
    if(module(0x16) || module(0x16)!=0x80012001) return 10;
    auto invoke_np=[&](unsigned id,unsigned a=0,unsigned b=0) {
        p.gpr[3]=a; p.gpr[4]=b;
        nova::resolve_hle("sceNp",id)(p);
        return p.gpr[3];
    };
    if(!invoke_np(0xa7bff757,128) || invoke_np(0xbd28fdbf,8192,4096) ||
       invoke_np(0xa7bff757,128) || p.load(128)!=UINT32_MAX || invoke_np(0x4885aa18)) return 11;
    if(module(0xf035)) return 12;
    auto trophy=[&](unsigned id,unsigned a=0) {
        p.gpr[3]=a; p.gpr[4]=p.gpr[5]=p.gpr[6]=0;
        nova::resolve_hle("sceNpTrophy",id)(p);
        return p.gpr[3];
    };
    if(trophy(0x39567781) || trophy(0x1c25470d,128) || !trophy(0xa7fabf4d)) return 13;
    if(trophy(0x623cd2dc,p.load(128)) || !trophy(0x623cd2dc,p.load(128)) ||
       trophy(0xa7fabf4d)) return 14;
    if(module(0xa)) return 15;
    p.gpr[3]=2048; p.gpr[4]=1; p.gpr[6]=4; p.gpr[7]=100; p.gpr[8]=1200; p.gpr[9]=1;
    nova::resolve_hle("cellSpurs",0x95180230)(p);
    if(p.gpr[3] || p.load(2056)!=4) return 16;
    p.gpr[3]=2048; p.gpr[4]=512; p.gpr[5]=4;
    nova::resolve_hle("cellSpurs",0x07529113)(p);
    if(p.gpr[3] || p.load(2072)!=p.load(512)) return 17;
    if(module(0x31)) return 18;
    p.pc=0;
    p.store(0,(48u<<26)|(1<<21)|128);
    p.store(4,(54u<<26)|(1<<21)|144);
    p.store(8,(50u<<26)|(2<<21)|144);
    p.store(12,(52u<<26)|(2<<21)|152);
    p.store(128,std::bit_cast<uint32_t>(1.1f));
    for(int i=0;i<4;i++) p.step();
    if(p.load(128)!=p.load(152)) return 19;
    p.gpr[3]=0;
    nova::resolve_hle("cellSysutilAvconfExt",0xc7020f62)(p);
    if(p.gpr[3]) return 20;
    p.gpr[4]=160;
    nova::resolve_hle("cellSysutilAvconfExt",0x655a0364)(p);
    if(p.gpr[3] || p.load(160)!=p.load(128)) return 21;
    auto init=nova::resolve_hle("cellSysmodule",0x63ff6ff9);
    auto fini=nova::resolve_hle("cellSysmodule",0x96c07adf);
    init(p);
    if(p.gpr[3] || !p.sysutil.loaded) return 22;
    init(p);
    if(p.gpr[3]!=0x80012001) return 23;
    fini(p);
    if(p.gpr[3] || p.sysutil.loaded || p.sysutil.spurs || p.sysutil.avconf) return 24;
}
