#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <string_view>
#include <vector>

// Two real PRX import tables: PSL1GHT sysmodule and sys_net. The guest
// owns its external 128-KiB work area; no host network is accessed.
namespace {
using U=uint32_t;
constexpr U start=0x100,fail=0xd00,proc=0x1000,imports=0x1040,stubs=0x1200,
    params=0x1400,save=0x1440,work=0x20000,size=128*1024;
enum I {load,unload,loaded,sysinit,sysexit,netinit,finalize,errloc,herrloc};
struct Guest{
 std::vector<uint8_t> buf=std::vector<uint8_t>(0x1500);U pc=start;
 void word(U a,U x){for(U n=0;n<4;n++)buf.at(a+n)=uint8_t(x>>(24-8*n));}
 void emit(U x){word(pc,x);pc+=4;}
 void imm(U r,U x){emit(0x3c000000u|(r<<21)|(x>>16));emit(0x60000000u|(r<<21)|(r<<16)|(x&65535));}
 void eq(U r,U x){emit(0x6c000000u|(r<<21)|(12u<<16)|(x>>16));emit(0x280c0000u|(x&65535));emit(0x40820000u|((fail-pc)&0xfffc));}
 void neq0(U r){emit(0x28000000u|(r<<16));emit(0x41820000u|((fail-pc)&0xfffc));}
 void lw(U r,U a,U base=0){emit(0x80000000u|(r<<21)|(base<<16)|a);}
 void sw(U r,U a,U base=0){emit(0x90000000u|(r<<21)|(base<<16)|a);}
 void call(I i,std::initializer_list<U> args={}){U r=3;for(auto v:args)imm(r++,v);emit(0x48000001u|((stubs+i*4-pc)&0x03fffffc));}
 void ok(I i,std::initializer_list<U> args={}){call(i,args);eq(3,0);}
 void bad(I i,std::initializer_list<U> args={}){call(i,args);neq0(3);}
 void field(U off,U value){imm(8,value);sw(8,params+off);}
 void lib(U at,U name,std::string_view s,U nids,U table,U first,std::initializer_list<U> ids){
   word(at,0x2c000001);word(at+4,ids.size());word(at+16,name);word(at+20,nids);word(at+24,table);
   std::copy(s.begin(),s.end(),buf.begin()+name);
   for(auto id:ids){word(nids,id);word(table,stubs+first*4);word(stubs+first*4,0x4e800020);++first;nids+=4;table+=4;}
 }
};
}
int main(){
 Guest g;g.word(0,0x7f454c46);g.word(4,0x02020100);g.word(16,0x00020015);g.word(20,1);
 g.word(28,start);g.word(36,64);g.word(52,0x00400038);g.word(56,0x00020000);g.word(64,1);g.word(68,7);
 g.word(100,g.buf.size());g.word(108,work+size+16);
 g.word(120,0x60000002);g.word(140,proc);g.word(164,32);g.word(proc,32);g.word(proc+4,0x1b434cec);
 g.word(proc+24,imports);g.word(proc+28,imports+88);
 g.lib(imports,0x1100,"cellSysmodule",0x1120,0x1160,load,{0x32267a31,0x112a5ee9,0x5a59e258,0x63ff6ff9,0x96c07adf});
 g.lib(imports+44,0x1110,"sys_net",0x1140,0x1180,netinit,{0x139a9e9b,0xb68d5625,0x6005cde1,0xc9157d30});
 g.word(params,work);g.word(params+4,size);
 g.ok(sysinit);g.ok(load,{0});g.ok(loaded,{0});g.bad(load,{0});g.bad(finalize);
 g.bad(netinit,{0});g.field(0,0);g.bad(netinit,{params});g.field(0,work);
 g.field(8,1);g.bad(netinit,{params});g.field(8,0);
 g.field(4,0xffff0000);g.bad(netinit,{params});g.field(4,size);
 g.ok(netinit,{params});g.bad(netinit,{params});g.bad(unload,{0});g.bad(sysexit);
 g.call(errloc);g.neq0(3);g.sw(3,save);g.imm(8,37);g.sw(8,0,3);
 g.call(herrloc);g.neq0(3);g.imm(8,11);g.sw(8,0,3);
 g.call(errloc);g.lw(8,0,3);g.eq(8,37);
 g.call(herrloc);g.lw(8,0,3);g.eq(8,11);
 g.ok(finalize);g.bad(finalize);g.ok(unload,{0});g.bad(loaded,{0});
 g.ok(load,{0});g.ok(netinit,{params});g.call(errloc);g.lw(8,0,3);g.eq(8,0);
 g.ok(finalize);g.ok(sysexit);g.bad(loaded,{0});
 g.imm(3,42);g.imm(11,3);g.emit(0x44000002);g.pc=fail;g.imm(3,35);g.imm(11,3);g.emit(0x44000002);
 std::ofstream f("open-offline-net.elf",std::ios::binary);f.write(reinterpret_cast<const char*>(g.buf.data()),g.buf.size());return !f;
}
