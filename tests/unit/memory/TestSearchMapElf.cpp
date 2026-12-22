#include "loader/elf/ELFLoader.hpp"
#include <iostream>

namespace {
using namespace nova;
constexpr uint32_t code=0x10000,data=0x20000;
Ppu guest() {
    Ppu e(0x140);
    e.store(0,0x7f454c46); e.store(4,0x02020100); e.store(16,0x00020015); e.store(20,1);
    e.store(28,code);e.store(36,64);e.store(52,0x00400038);e.store(56,2u<<16);
    auto ph=[&](unsigned pos,unsigned rights,unsigned from,unsigned addr,unsigned n) {
        e.store(pos,1);e.store(pos+4,rights);e.store(pos+12,from);e.store(pos+20,addr);
        e.store(pos+36,n);e.store(pos+44,n);
    };
    ph(64,5,0xf0,code,12);ph(120,6,0x100,data,64);
    e.store(0xf0,0x44000002); e.store(0xf4,0x39600003);e.store(0xf8,0x44000002);
    return load_elf(e.memory);
}
void check(bool pass,const char* msg) {if(!pass) throw std::runtime_error(msg);}
}
int main() try {
    auto p=guest();
    auto call=[&](uint32_t nr,uint64_t a,uint64_t b,uint64_t c,uint64_t d) {
        p.pc=code; p.gpr[11]=nr; p.gpr[3]=a; p.gpr[4]=b; p.gpr[5]=c; p.gpr[6]=d;
        return execute(p,3);
    };
    auto alloc=[&](uint32_t bytes,uint32_t flags) {
        p.gpr[3]=bytes; p.gpr[4]=flags; p.gpr[5]=data+4;
        resolve_hle("sysPrxForUser",0xb257540b)(p); check(p.gpr[3]==0,"allocation");
        return p.load(data+4);
    };
    auto unmap=[&](uint32_t at,uint32_t id) {
        p.gpr[3]=at;p.gpr[4]=data+12;resolve_hle("sysPrxForUser",0x4643ba6e)(p);
        check(!p.gpr[3] && p.load(data+12)==id,"unmap");
    };
    check(!call(330,0x10000000,0x20f,0,data),"reserve VA");
    const auto area=p.load(data),small=alloc(65536,0x200),big=alloc(1<<20,0x400),third=alloc(65536,0x200);
    constexpr uint32_t rw=0x40000,ro=0x80000,fault=0x8001000d,invalid=0x80010002;
    auto free=p.pages.available();
    p.store(data+8,0x76543210);
    check(call(337,area+65536,small,rw,data+8)==invalid,"non-base area");
    check(call(337,area,UINT32_MAX,rw,data+8)==0x80010005,"unknown object");
    check(call(337,area,small,~uint64_t(0),data+8)==invalid,"unknown rights");
    check(call(337,area,small,rw,code)==fault && call(337,area,small,rw,area)==fault,"invalid output");
    check(p.vm.mappings.empty() && p.load(data+8)==0x76543210,"failure side effects");
    check(!call(337,area,small,rw,data+8) && p.load(data+8)==area,"first mapping");
    p.store(area,0x31415926);
    check(call(337,area,small,rw,data+8)==0x8001000a,"duplicate mapping");
    check(!call(337,area,big,ro,data+8) && p.load(data+8)==area+(1<<20),"alignment");
    bool denied=false; try {p.store(area+(1<<20),1);} catch(const std::out_of_range&) {denied=true;}
    check(denied && p.load(area+(1<<20))==0,"read-only protection");
    check(!call(337,area,third,rw,data+8) && p.load(data+8)==area+65536,"first fitting hole");
    unmap(area,small);
    check(!call(337,area,small,rw,data+8) && p.load(data+8)==area && p.load(area)==0x31415926,
          "search reused hole, preserved backing");
    check(p.pages.available()==free,"map consumed physical quota twice");
    unmap(area,small);
    check(!call(330,0x10000000,0x40f,0,data),"reserve second area");
    check(call(337,p.load(data),small,rw,data+8)==0x80010010,"incompatible page size");
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
