#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <vector>

// Original ELF64/PPC64 guest. Every check happens inside the guest, including
// reading back the queue payload. No pre-bound host imports or host scheduler.
namespace {
using U=uint32_t;
constexpr U entry=0x100, fail=0xf00, proc=0x1000, imp=0x1040, stubs=0x1200,
    group=0x2000, queue=0x3000, slots=0x3100, input=0x3200, output=0x3240,
    info=0x3300, count=0x3480, threads=0x3490;
struct Guest {
    std::vector<uint8_t> bytes=std::vector<uint8_t>(0x4000);
    U pc=entry;
    void word(U at,U val){for(U i=0;i<4;++i)bytes.at(at+i)=uint8_t(val>>(24-8*i));}
    void emit(U val){word(pc,val);pc+=4;}
    void li(U reg,U val){emit((14u<<26)|(reg<<21)|(val&65535));}
    void check(U reg,U val) {
        emit(0x6c000000u|(reg<<21)|(12u<<16)|(val>>16)); // xoris r12,reg,high
        emit(0x280c0000u|(val&65535));                  // cmplwi r12,low
        emit(0x40820000u|((fail-pc)&0xfffc));
    }
    void value(U addr,U val){emit(0x81000000u|addr);check(8,val);}
    void library(U pos,U names,std::string_view lib,U nids,U pointers,
                 U first,std::initializer_list<U> funcs) {
        word(pos,0x2c000001);word(pos+4,funcs.size());word(pos+16,names);
        word(pos+20,nids);word(pos+24,pointers);
        std::copy(lib.begin(),lib.end(),bytes.begin()+names);
        for(U nid:funcs) {word(nids,nid);word(pointers,stubs+4*first);
            word(stubs+4*first++,0x4e800020);nids+=4;pointers+=4;}
    }
    void call(U index,std::initializer_list<U> args,U result=0) {
        U r=3;for(U v:args)li(r++,v);
        emit(0x48000001u|((stubs+4*index-pc)&0x03fffffc));check(3,result);
    }
    void exit(U code){li(3,code);li(11,3);emit(0x44000002);}
};
}
int main(){
    enum { load,init,query,ids,attach,detach,lfinit,push,pop,fini };
    Guest g;
    g.word(0,0x7f454c46);g.word(4,0x02020100);g.word(16,0x00020015);g.word(20,1);
    g.word(28,entry);g.word(36,64);g.word(52,0x00400038);g.word(56,0x00020000);
    g.word(64,1);g.word(68,7);g.word(100,g.bytes.size());g.word(108,g.bytes.size());
    g.word(120,0x60000002);g.word(140,proc);g.word(164,32);
    g.word(proc,32);g.word(proc+4,0x1b434cec);g.word(proc+24,imp);g.word(proc+28,imp+88);
    g.library(imp,0x1100,"cellSysmodule",0x1120,0x1160,load,{0x32267a31});
    g.library(imp+44,0x1110,"cellSpurs",0x1124,0x1164,init,
              {0xacfc8dbc,0x1f402f8f,0x6c960f6d,0x1656d49f,0x73e06f91,
               0x011ee38b,0x8a85674d,0x35dae22b,0xca4c4600});
    constexpr U invalid=0x80410702, alignment=0x80410710, missing=0x80410711,
                state=0x8041070f, busy=0x8041070a, sentinel=0xc0ffee77;
    g.word(group,sentinel);g.word(group-4,sentinel);g.word(group+4096,sentinel);g.word(count,2);
    g.call(init,{group,2,100,1001,1},state);g.call(load,{10});
    g.call(init,{0,2,100,1001,1},missing);g.call(init,{group+4,2,100,1001,1},alignment);
    g.call(init,{group,0,100,1001,1},invalid);g.call(init,{group,7,100,1001,0},invalid);
    g.call(init,{group,2,256,1001,1},invalid);g.call(init,{group,2,100,3072,1},invalid);
    g.value(group,sentinel);
    g.call(init,{group,2,100,1001,1});g.call(init,{group,2,100,1001,0},busy);
    g.value(group-4,sentinel);g.value(group+4096,sentinel);
    g.call(query,{group,info});g.value(info,2);g.value(info+4,100);g.value(info+8,1001);
    g.value(info+12,0x01000000u);g.value(info+104,0);
    g.call(ids,{group,threads,count});g.value(count,2);
    g.emit(0x81000000u|threads);g.emit(0x81200000u|(threads+4));
    g.emit(0x7c084800u);g.emit(0x41820000u|((fail-g.pc)&0xfffc)); // IDs must differ
    g.call(lfinit,{group|1,queue,slots,16,2,3});g.call(attach,{queue});
    g.call(fini,{group},busy);
    for(U n=0;n<4;++n) {
        const U expected=0x24681357u+n;g.word(input+4*n,expected);g.word(output+4*n,sentinel);
    }
    g.call(push,{queue,input,0});g.call(pop,{queue,output,0});
    for(U n=0;n<4;++n)g.value(output+4*n,0x24681357u+n);
    g.call(detach,{queue});g.call(fini,{group});g.call(query,{group,info},state);
    g.call(init,{group,1,240,1000,0});g.call(query,{group,info});
    g.value(info,1);g.value(info+12,0);g.call(fini,{group});g.exit(42);
    if(g.pc>=fail)throw std::runtime_error("fixture code overlaps failure path");
    g.pc=fail;g.exit(35);
    std::ofstream f("open-spurs-startup.elf",std::ios::binary);
    f.write(reinterpret_cast<const char*>(g.bytes.data()),g.bytes.size());
    return !f;
}
