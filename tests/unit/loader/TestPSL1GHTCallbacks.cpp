#include "loader/elf/ELFLoader.hpp"
#include <fstream>
#include <iostream>

namespace {
using namespace nova;
constexpr unsigned code=0x10000,data=0x20000,crt=0x10000000,opd=data+0x20,cb=code+0x100,
                   sh=0xb00,pt=64,opdh=sh+128;
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
Ppu fixture() {
    Ppu f(4096);
    f.store(0,0x7f454c46);f.store(4,0x02020100);f.store(16,0x00020015);f.store(20,1);
    f.store(28,crt);f.store(36,pt);f.store(44,sh);f.store(52,0x400038);
    f.store(56,0x050040);f.store(60,0x30001);
    auto ph=[&](unsigned i,unsigned type,unsigned flags,unsigned off,unsigned va,unsigned len) {
        auto h=pt+56*i;f.store(h,type);f.store(h+4,flags);f.store(h+12,off);f.store(h+20,va);
        f.store(h+36,len);f.store(h+44,len);
    };
    ph(0,1,5,0x400,code,0x300);ph(1,1,6,0x800,data,0x100);ph(2,1,4,0x780,crt,24);
    ph(3,0x60000001,0,0x600,code+0x200,32);ph(4,0x60000002,0,0x660,code+0x260,32);
    f.store(0x780,code);f.store(0x784,code);
    f.store(0x600,32);f.store(0x604,0x13bcc5f6);f.store(0x608,0x9000);f.store(0x614,0x40000);
    f.store(0x660,32);f.store(0x664,0x1b434cec);f.store(0x678,code+0x180);f.store(0x67c,code+0x1ac);
    f.store(0x580,0x2c000001);f.store(0x584,2);f.store(0x590,code+0x1c0);f.store(0x594,code+0x1d0);
    f.store(0x598,data);std::memcpy(f.memory.data()+0x5c0,"cellSysutil",12);
    f.store(0x5d0,0x9d98afa0);f.store(0x5d4,0x189a74da);
    f.store(0x800,code+0x140);f.store(0x804,code+0x144);
    f.store(0x540,0x4e800020);f.store(0x544,0x4e800020);
    f.store(0x824,cb);f.store(0x82c,data+0x80);
    // Lookalike in the same genuine mapping, but outside .opd.
    f.store(0x85c,cb);f.store(0x864,data+0x80);
    std::memcpy(f.memory.data()+0xa00,"\0.shstrtab\0.opd\0",16);
    f.store(sh+64,1);f.store(sh+68,3);f.store(sh+64+28,0xa00);f.store(sh+64+36,16);
    f.store(opdh,11);f.store(opdh+4,1);f.store(opdh+12,7);f.store(opdh+20,opd);
    f.store(opdh+28,0x820);f.store(opdh+36,48);f.store(opdh+52,8);
    // PPC64: materialize the native function descriptor then pass its +16 tail.
    unsigned at=0x400;
    auto emit=[&](unsigned op){f.store(at,op);at+=4;};
    auto branch=[&](unsigned dest){emit(0x48000001|((dest-(at+code-0x400))&0x03fffffc));};
    emit(0x38600000);emit(0x3c800002);emit(0x60840020);emit(0x38840010);emit(0x38a00007);
    branch(code+0x140);emit(0x2c030000);emit(0x40820020);
    branch(code+0x144);emit(0x2c030000);emit(0x40820014);
    emit(0x3860002a);emit(0x39600003);emit(0x44000002);emit(0x60000000);
    emit(0x38600023);emit(0x39600003);emit(0x44000002);
    // Callback writes status, user data and the real function TOC before returning normally.
    f.store(0x500,0x90620000);f.store(0x504,0x90a20004);f.store(0x508,0x90420008);f.store(0x50c,0x4e800020);
    return f;
}
unsigned attach(Ppu& p,unsigned ptr){
    p.gpr[3]=0;p.gpr[4]=ptr;p.gpr[5]=7;resolve_hle("cellSysutil",0x9d98afa0)(p);return unsigned(p.gpr[3]);
}
}
int main(int argc,char** argv)try{
    auto f=fixture();
    if(argc==2){std::ofstream o(argv[1],std::ios::binary);o.write((const char*)f.memory.data(),f.memory.size());return !o;}
    auto orig=f.memory;
    {HybridModuleManager m;auto p=load_elf(f.memory,&m);
    check(!attach(p,opd+16),"raw PSL1GHT callback registration failed");
    check(attach(p,data+0x58+16) && attach(p,opd+12),"forged or off-stride callback accepted");
    p.sysutil.pending.push_back({0x131,0x456});
    check(execute(p,200,&m)==42,"callback guest exit");
    check(p.load(data+0x80)==0x131 && p.load(data+0x84)==7 && p.load(data+0x88)==data+0x80,
          "event not delivered with guest TOC");
    check(f.memory==orig && !p.load(opd+16),"source or guest bytes changed by loader");
    p.store(opd+12,data+0x88);check(attach(p,opd+16),"changed native TOC accepted");
    p.store(opd+12,data+0x80);p.store(opd+20,9);check(attach(p,opd+16),"half-filled compact word accepted");
    p.store(opd+20,0);p.store(opd+4,cb+4);check(attach(p,opd+16),"changed native entry accepted");
    p.store(opd+4,cb);p.pages.clear();check(attach(p,opd+16),"unmapped record accepted");}
    {auto finalized=fixture();finalized.store(0x830,cb);finalized.store(0x834,data+0x80);
    auto done=load_elf(finalized.memory);check(!attach(done,opd+16),"already finalized descriptor rejected");}
    auto reject=[&](unsigned off,unsigned val){
        auto bad=fixture();bad.store(off,val);
        try {auto cpu=load_elf(bad.memory);check(attach(cpu,opd+16),"invalid input produced a callback");}
        catch(const std::out_of_range&){return;}
    };
    reject(opdh+36,47);reject(opdh+20,opd+4);reject(opdh+28,0x828);reject(opdh+4,8);
    reject(opdh+12,4);reject(opdh+52,1);reject(0x820,1);reject(0x824,data+0x80);
    reject(opdh+60,16);reject(opdh+36,0x108);reject(0x824,code+0x304);
    reject(0x824,cb+1);reject(0x828,1);reject(opdh,1);reject(0x830,1);
    {auto duplicate=fixture();duplicate.store(60,0x40001);
    std::copy_n(duplicate.memory.begin()+opdh,64,duplicate.memory.begin()+opdh+64);
    auto dup=load_elf(duplicate.memory);check(attach(dup,opd+16),"duplicate section name accepted");}
    auto ordinary=fixture();ordinary.store(28,code); // not the PSL1GHT crt entry
    auto nonpsl=load_elf(ordinary.memory);check(attach(nonpsl,opd+16),"non-PSL1GHT treated as raw");
    std::cout<<"raw ELF callback: registered, polled and returned with validated entry/TOC\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
