#include "loader/elf/ELFLoader.hpp"
#include <iostream>
#include <sstream>
#include "kernel/LV2Kernel.hpp"

namespace {
using namespace nova;
constexpr uint32_t code=0x10000,map=0x20000,desc=0x10000000,ph=64,sh=0xc00;
constexpr uint32_t lib=0x500,fnid=0x560,first=0x480,data=0x800;
Ppu fixture() {
    Ppu e(4096);
    e.store(0,0x7f454c46); e.store(4,0x02020100); e.store(16,0x00020015); e.store(20,1);
    e.store(28,desc); e.store(36,ph); e.store(44,sh); e.store(52,0x00400038);
    e.store(56,0x00050040); e.store(60,0x00060001);
    auto hdr=[&](unsigned i,unsigned t,unsigned flags,unsigned off,unsigned addr,unsigned n) {
        auto h=ph+i*56;
        e.store(h,t); e.store(h+4,flags); e.store(h+12,off); e.store(h+20,addr);
        e.store(h+36,n); e.store(h+44,n);
    };
    hdr(0,1,5,0x400,code,0x300); hdr(1,1,4,0x780,desc,24); hdr(2,1,6,data,map,12);
    hdr(3,0x60000001,0,0x640,code+0x240,32); hdr(4,0x60000002,0,0x600,code+0x200,40);
    e.store(0x780,code); e.store(0x784,code);
    e.store(0x640,32); e.store(0x644,0x13bcc5f6); e.store(0x648,0x9000); e.store(0x654,0x40000);
    e.store(0x600,40); e.store(0x604,0x1b434cec); e.store(0x618,code+0x100); e.store(0x61c,code+0x158);
    // A: two imports, B: one. NID runs sort A,B but slot runs sort B,A.
    auto record=[&](unsigned p,unsigned name,unsigned ids,unsigned slots) {
        e.store(p,0x2c000001); e.store(p+4,0x90000); e.store(p+16,code+name);
        e.store(p+20,code+ids); e.store(p+24,map+slots);
    };
    record(lib,0x180,0x160,4); record(lib+44,0x190,0x168,0);
    std::memcpy(e.memory.data()+0x580,"sys_libc",9);
    std::memcpy(e.memory.data()+0x590,"unused",7);
    e.store(0x5a0,0x41424300);
    e.store(fnid,0x2f45d39c); e.store(fnid+4,0x831d70a5); e.store(fnid+8,0x12340000);
    e.store(data,code+0x88); e.store(data+4,code+0x80); e.store(data+8,code+0x84);
    e.store(0x400,0x3c600001); e.store(0x404,0x606301a0);
    e.store(0x408,0x48000079); e.store(0x40c,0x39600003); e.store(0x410,0x44000002);
    for(unsigned j=0;j<3;j++) e.store(first+j*4,0x60000000);
    size_t next=1;
    auto section=[&](unsigned i,const char* name,unsigned type,unsigned flags,unsigned va,unsigned off,unsigned len) {
        auto h=sh+i*64;
        std::strcpy(reinterpret_cast<char*>(e.memory.data()+0x900+next),name);
        e.store(h,next); next+=std::strlen(name)+1;
        e.store(h+4,type); e.store(h+12,flags); e.store(h+20,va); e.store(h+28,off); e.store(h+36,len);
    };
    section(1,".shstrtab",3,0,0,0x900,128);
    section(2,".lib.stub",1,3,code+0x100,lib,88); section(3,".rodata.sceFNID",1,2,code+0x160,fnid,12);
    section(4,".data.sceFStub",1,3,map,data,12); section(5,".sceStub.text",1,6,code+0x80,first,12);
    return e;
}

void verify_static_gcm() {
    auto e=fixture();
    std::memcpy(e.memory.data()+0x580,"cellGcmSys",11);
    std::memcpy(e.memory.data()+0x590,"cellGcmSys",11);
    e.store(fnid,0xe315a0b2); // get configuration
    const uint32_t highOut=0x11000000,h=ph+5*56;
    e.store(56,0x00060040);e.store(h,1);e.store(h+4,6);e.store(h+12,0x830);
    e.store(h+20,highOut);e.store(h+36,32);e.store(h+44,32);
    e.store(0x420,0x48000061); // bl the configuration import
    e.store(0x424,0x39600003);e.store(0x428,0x44000002);
    e.store(0x400,0x48000089); // bl the validated GCM import stub
    e.store(0x404,0x39600003);e.store(0x408,0x44000002);
    HybridModuleManager m;
    if(load_elf(e.memory,&m).sysutil.gcm.loaded) throw std::runtime_error("unknown import made GCM resident");
    e.store(fnid+8,0x15bae46b);
    auto p=load_elf(e.memory,&m);
    const uint32_t tmp=uint32_t(p.gpr[1])-64,MiB=1u<<20;
    auto& r=p.gpr;
    Lv2 lv2;
    auto sc=[&](unsigned nr,uint64_t a,uint64_t b,uint64_t c,uint64_t d) {
        r[11]=nr;r[3]=a;r[4]=b;r[5]=c;r[6]=d;lv2.dispatch(p);return r[3];
    };
    auto check=[](bool ok,const char* why){if(!ok) throw std::runtime_error(why);};
    check(!sc(330,256*MiB,0x40f,0,tmp),"reserve IO");
    const auto va=p.load(tmp);
    auto add=[&](uint32_t n,uint32_t rights) {
        r[3]=n;r[4]=0x400;r[5]=tmp+4;resolve_hle("sysPrxForUser",0xb257540b)(p);
        check(!r[3],"allocate real IO backing");
        check(!sc(337,va,p.load(tmp+4),rights,tmp+8),"map IO");
    };
    auto run=[&](uint32_t out,uint32_t cmd) {
        p.pc=code;r[3]=out;r[4]=cmd;r[5]=32*MiB;r[6]=va;
        return execute(p,6,&m);
    };
    p.store(tmp+12,0x1234abcd);
    add(31*MiB,0x40000);
    check(run(tmp+12,MiB)==0x802100ff && !p.sysutil.gcm.context && p.load(tmp+12)==0x1234abcd,
          "GCM accepted incomplete IO or changed output");
    add(MiB,0x80000);
    check(run(tmp+12,MiB)==0x802100ff && !p.sysutil.gcm.context,"GCM accepted read-only tail");
    const auto tail=p.load(tmp+8),id=p.load(tmp+4);
    r[3]=tail;r[4]=tmp+16;resolve_hle("sysPrxForUser",0x4643ba6e)(p);
    check(!r[3] && p.load(tmp+16)==id && !sc(337,va,id,0x40000,tmp+8),"remap RW");
    check(run(code,MiB)==0x802100ff && run(tmp+12,33*MiB)==0x802100ff &&
          !p.sysutil.gcm.context && p.load(tmp+12)==0x1234abcd,"bad GCM output or command size");
    check(run(tmp+12,MiB)==0,"statically imported GCM did not initialize");
    const auto ctx=p.load(tmp+12);
    check(ctx && p.load(ctx)==va && p.load(ctx+4)==va+MiB-4 && p.load(ctx+8)==va &&
          p.sysutil.gcm.translate(va+32*MiB-4,false)==32*MiB-4,"wrong FIFO context/IO mapping");
    check(run(tmp+12,MiB)==0x802100ff && p.load(tmp+12)==ctx,"duplicate init changed context");
    auto config=[&](uint32_t out) {p.pc=code+0x20;r[3]=out;return execute(p,6,&m);};
    p.store(highOut,0x1234abcd);p.store(highOut+28,0xc0ffee12);
    check(config(highOut+12)==0x802100ff && config(desc)==0x802100ff &&
          config(p.backing(highOut,4,MemoryManager::Write))==0x802100ff &&
          !p.load(highOut+12),"partial, read-only or hidden backing config target accepted");
    check(config(highOut+4)==0 && p.load(highOut+4)==0xc0000000 && p.load(highOut+8)==va &&
          p.load(highOut+12)==249*MiB && p.load(highOut+16)==32*MiB &&
          p.load(highOut)==0x1234abcd && p.load(highOut+28)==0xc0ffee12,
          "configuration not delivered to valid sparse guest range");
}

}
int main() try {
    verify_static_gcm();
    auto e=fixture();
    HybridModuleManager modules;
    const auto original=e.memory;
    auto cpu=load_elf(e.memory,&modules);
    std::ostringstream report;
    if(modules.check_imports(cpu,report) || !report.str().contains("modules=2 imports=3 HLE=2 LLE=0 missing=1 invalid=0") ||
       execute(cpu,30,&modules)!=3 || e.memory!=original || cpu.load(code+0x104)!=0x90000) return 1;
    auto reject=[&](uint32_t off,uint32_t value) {
        auto copy=fixture(); copy.store(off,value);
        try {load_elf(copy.memory,&modules);} catch(const std::runtime_error&) {return;}
        throw std::runtime_error("invalid fixture accepted at "+std::to_string(off));
    };
    reject(44,0xfffffff0); reject(60,0x00060007); reject(sh+64+36,8);
    reject(sh+3*64+28,fnid+4); reject(sh+4*64+36,8); reject(sh+5*64+12,0);
    reject(lib+44+20,code+0x160); reject(lib+24,map+8); reject(data+4,code+0x7c);
    reject(data+4,code+0x81); reject(data+4,code+0x84); reject(lib+4,0x90003);
    reject(0x61c,code+0x15c); reject(ph+2*56+4,4); reject(0x618,code+0x104);
    // A failed load must not discard a previously staged manager.
    auto again=load_elf(e.memory); if(execute(again,30,&modules)!=3) return 2;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 3;}
