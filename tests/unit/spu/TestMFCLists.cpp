#include "spu/SPU.hpp"
#include <iostream>
namespace {
using nova::Ppu;
using nova::Spu;
void check(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}
template<class F> void reject(F f,std::string_view expected) {
    try { f(); }
    catch(const std::exception& e) {
        if(std::string_view(e.what()).starts_with(expected)) return;
        throw;
    }
    throw std::runtime_error("invalid MFC list accepted");
}
struct Harness {
    Ppu p{4096};
    Spu s;
    void word(unsigned addr,uint32_t value) {
        for(unsigned i=0;i<4;++i) s.ls.at(addr+i)=value>>(24-i*8);
    }
    uint32_t channel(unsigned instr,unsigned channel,uint32_t value=0) {
        s.reg[7][0]=value;
        word(s.pc,(instr<<21)|(channel<<7)|7);
        s.step(&p);
        return s.reg[7][0];
    }
    void write(unsigned ch,unsigned value) {channel(0x10d,ch,value);check(!s.waiting,"unexpected MFC write stall");}
    uint32_t read(unsigned ch) {return channel(0xd,ch);}
    uint32_t count(unsigned ch) {return channel(0xf,ch);}
    void config(unsigned local,unsigned list,unsigned size,unsigned tag) {
        write(16,local);write(17,0);write(18,list);write(19,size);write(20,tag);
    }
};
}
int main() try {
    Harness h;
    h.p.store(0x104,0x01020304);
    h.p.store(0x204,0xdeadbeef);
    h.p.store(0x244,0x12345678);
    h.p.store(0x300,0xfaceb00c);h.p.store(0x30c,0x13579bdf);
    h.word(0x1000,0x80000004);h.word(0x1004,0x104);
    h.word(0x1008,0);h.word(0x100c,0xffffffff); // skipped, does not consume LS
    h.word(0x1010,0x80000004);h.word(0x1014,0x204);
    h.word(0x1018,0x80000010);h.word(0x101c,0x300); // last flag ignored
    h.write(1,2);h.config(0x2000,0x1000,32,3);h.write(21,0x45);
    check(h.s.word(0x2004)==0x01020304 && !h.s.word(0x2014) && h.count(21)==15 &&
          h.count(25)==1 && h.read(0)==2 && h.read(25)==8 && !h.count(25),
          "list executed past its first stall or failed to notify");
    h.write(2,2);
    h.write(22,0x18);h.write(23,0);
    check(h.read(24)==0x10,"immediate tag status included unfinished list");
    h.write(23,1);
    check(h.read(24)==0x10,"ANY query did not complete for an independent tag");
    h.write(23,2);
    check(!h.count(24),"ALL query completed before list finished");
    auto pc=h.s.pc;h.read(24);
    check(h.s.waiting && h.s.pc==pc,"reading a pending tag response should stall");
    h.word(0x1014,0x244); // following element must be read after ACK
    h.write(26,2);
    check(!h.s.word(0x2014) && !h.count(25),"wrong tag unstalled the list");
    h.write(26,3);
    check(h.s.word(0x2014)==0x12345678 && !h.s.word(0x2020) && !h.count(24) &&
          h.read(25)==8 && h.read(0)==2,"edited element or second stall lost");
    h.write(2,2);h.write(26,3);
    check(h.s.word(0x2020)==0xfaceb00c && h.s.word(0x202c)==0x13579bdf &&
          h.count(21)==16 && !h.count(25) && h.read(24)==0x18,"final element or tag completion incorrect");

    h.word(0x2108,0xfedcba98);h.word(0x2110,0x124578ab);h.word(0x211c,0x11223344);
    h.word(0x1100,4);h.word(0x1104,0x508);
    h.word(0x1108,16);h.word(0x110c,0x600);
    auto line=h.p.reservations.reserve(0x508,h.p.memory);
    h.config(0x2100,0x1100,16,4);h.write(21,0x26);
    check(h.p.load(0x508)==0xfedcba98 && h.p.load(0x600)==0x124578ab &&
          h.p.load(0x60c)==0x11223344 && !line->valid,"PUTL data or reservation state incorrect");

    h.config(0x2200,0x1104,16,5);reject([&]{h.write(21,0x44);},"invalid MFC list range");
    h.word(0x1100,0x00008004);
    h.config(0x2200,0x1100,8,5);reject([&]{h.write(21,0x44);},"invalid MFC list element flags");
    h.config(0x2200,0x1100,0,5);h.write(21,0x44); // an empty list is legal
    check(!h.s.word(0x2200) && h.count(21)==16,"rejected/empty list changed local data or queue");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
