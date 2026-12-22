#include "loader/elf/ELFLoader.hpp"
#include <iostream>
#include <sstream>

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
}
int main() try {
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
