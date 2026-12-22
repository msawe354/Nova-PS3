#include "spu/SPU.hpp"
#include <iostream>
using W=uint32_t;
static uint64_t ticks=100,reads=0;
static uint64_t clock_tick() { ++reads; return ticks; }
static W channel(W op,W ch,W reg) { return (op<<21)|(ch<<7)|reg; }
static void put(nova::Spu& s,W at,W ins) {
    for(unsigned j=0;j<4;++j) s.ls[at+j]=uint8_t(ins>>(24-8*j));
}
int main() {
    nova::Spu s;
    s.read_ticks=clock_tick;
    constexpr W nop=0x201u<<21,tm=0x20,wr=0x10d,rd=0xd,count=0xf;
    // An original guest writes WrDec, enables interrupts with BIE and then
    // executes ordinary non-channel code. Handler records SRR0, masks/ACKs
    // the timer, and returns to the interrupted NOP with IRETE.
    put(s,0,channel(rd,15,10)); put(s,4,channel(wr,1,0));
    put(s,8,channel(wr,2,1)); put(s,12,(0x1aau<<21)|(0x10<<14));
    put(s,0x40,channel(wr,1,1)); put(s,0x44,channel(wr,7,2));
    put(s,0x48,(0x1a8u<<21)|(0x10<<14)|(3<<7));
    put(s,0x80,nop);put(s,0x84,nop);
    s.reg[1][0]=tm; s.reg[2][0]=2; s.reg[3][0]=0x80; s.pc=0x40;
    s.step(); s.step(); s.step();
    if(s.pc!=0x80 || !s.interrupts_enabled) return 1;
    ticks+=2; s.step(); // at zero, not yet negative
    if(s.pc!=0x84 || !s.interrupts_enabled || s.events&tm) return 2;
    ++ticks; s.step(); // interrupt arrives without any timer poll
    if(s.pc!=4 || s.interrupts_enabled || s.reg[10][0]!=0x84 || !(s.events&tm)) return 3;
    s.step(); s.step(); s.step();
    if(s.pc!=0x84 || !s.interrupts_enabled || s.events&tm) return 4;
    auto before=reads; ticks+=2500; s.step(); // disabled and stopped: no host-clock read
    if(s.pc!=0x88 || reads!=before) return 5;

    auto read=[&](W ch,W op=0xd) {
        nova::Spu::Quad data{};
        if(!s.channel_op(nullptr,op,ch,data)) throw std::runtime_error("blocked test read");
        return data[0];
    };
    auto write=[&](W ch,W value) {
        nova::Spu::Quad data{value};
        if(!s.channel_op(nullptr,wr,ch,data)) throw std::runtime_error("blocked test write");
    };
    if(read(8)!=UINT32_MAX || read(7,count)!=1 || read(8,count)!=1) return 6;
    // A mask-only write does not stop counting. ACK while enabled drains the
    // latch but leaves the counter running; it may cross zero again.
    write(7,1); write(1,tm); ticks+=2;
    if(read(0,count)!=1 || read(0)!=tm || read(8)!=UINT32_MAX) return 7;
    write(2,tm); ++ticks; if(read(8)!=UINT32_MAX-1 || read(0,count)!=0) return 8;
    ticks+=uint64_t{1}<<32; if(read(0,count)!=1 || read(8)!=UINT32_MAX-1) return 9;
    // ACK while masked also stops a positive counter with NO pending event.
    write(1,0); write(2,tm); write(7,12); ticks+=2; write(2,tm); ticks+=9;
    if(read(8)!=10 || read(0,count)!=0) return 10;
    // Reload that changes the sign 0 -> 1 latches Tm even while masked.
    write(7,0x80000000u); if(read(0,count)) return 11;
    write(1,tm); if(read(0)!=tm) return 12; write(2,tm);
    write(7,0x80000001u); if(read(0,count)) return 13; // 1 -> 1, no edge
    // Expiry while masked must survive a reload prior to any status read.
    write(1,0); write(7,0); ++ticks; write(7,123); write(1,tm);
    if(read(0,count)!=1 || read(0)!=tm || read(8)!=123) return 14;
    std::cout<<"SPU timer interrupt, masked stop, reload edges and repeated wrap passed\n";
}
