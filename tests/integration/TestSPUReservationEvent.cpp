#include "spu/SPU.hpp"
#include <iostream>

namespace {
using W=uint32_t;
constexpr W lr=0x400;
void check(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
struct Guest {
    nova::Spu s; nova::Ppu p{4096}; W end=0;
    void emit(W op) { for(unsigned j=0;j<4;++j) s.ls[end+j]=uint8_t(op>>(24-8*j)); end+=4; }
    void wr(unsigned ch,W n) { emit((0x210u<<21)|(n<<7)|4); emit((0x10du<<21)|(ch<<7)|4); }
    void rd(unsigned ch,unsigned rt) { emit((0xdu<<21)|(ch<<7)|rt); }
    void count(unsigned ch,unsigned rt) { emit((0xfu<<21)|(ch<<7)|rt); }
    void run() { while(s.pc<end && !s.stopped) {s.step(&p);if(s.waiting)break;} }
    void store(W addr,W value) {
        p.gpr[1]=addr; p.gpr[2]=value; p.pc=0;
        p.store(0,(36u<<26)|(2<<21)|(1<<16)); p.step(); // stw r2,0(r1)
    }
};
}
int main() try {
    Guest g;
    constexpr W line=0x500,other=line+128;
    g.store(line+124,0x11223344);
    g.wr(16,0x1000);g.wr(18,line);g.wr(21,0xd0);g.rd(27,6);g.wr(1,lr);
    W wait=g.end;g.rd(0,7);g.run();
    check(g.s.reg[6][0]==4 && g.s.word(0x107c)==0x11223344 && g.s.pc==wait && g.s.waiting,
          "SPU did not acquire line and block on RdEventStat");
    g.store(other,9);g.run();check(g.s.pc==wait,"store to next line caused spurious Lr");
    g.store(line+124,0x11223344); // a same-value store still loses the reservation
    g.run();check(g.s.pc==g.end && g.s.reg[7][0]==lr && !g.s.waiting,
                  "SPU stuck after PPU stored to reserved line");
    g.rd(0,8);g.wr(2,lr);g.count(0,9);g.wr(21,0xb4);g.rd(27,10);g.count(0,11);g.run();
    check(g.s.reg[8][0]==lr && !g.s.reg[9][0] && g.s.reg[10][0]==1 && !g.s.reg[11][0],
          "read consumed Lr, failed PUTLLC reasserted it, or ACK did not clear the event");

    // DMA from a second SPU while masked. A new reservation must not erase
    // the old loss; later *successful* PUTLLC consuming its own ticket is not
    // an external loss.
    g.wr(1,0);g.wr(21,0xd0);g.rd(27,6);g.run();
    nova::Spu writer; writer.ls[0]=0xed;
    writer.transfer(nova::Spu::Dma::Put,g.p,line,0,16);
    g.wr(21,0xd0);g.rd(27,6);g.count(0,12);g.wr(1,lr);g.rd(0,13);g.wr(2,lr);
    g.wr(21,0xb4);g.rd(27,14);g.count(0,15);g.run();
    check(!g.s.reg[12][0] && g.s.reg[13][0]==lr && !g.s.reg[14][0] && !g.s.reg[15][0],
          "masked DMA loss or self-completion reported incorrectly");
    // The Cell BE hardware handbook distinguishes local reservation resets
    // from external snoops. Neither same- nor different-line GETLLAR writes
    // main storage by itself, so neither should manufacture a fresh Lr.
    g.wr(21,0xd0);g.rd(27,6);g.wr(21,0xd0);g.rd(27,6);g.count(0,16);
    g.wr(18,other);g.wr(21,0xd0);g.rd(27,6);g.count(0,17);g.run();
    check(!g.s.reg[16][0] && !g.s.reg[17][0],"local GETLLAR replacement manufactured Lr");
    // Matching immediate/queued unconditional stores consume a reservation
    // without generating the external-snoop event.
    for(W cmd:{0xb0u,0xb8u}) {
        g.wr(21,cmd);if(cmd==0xb0) g.rd(27,6);
        g.count(0,19);g.wr(21,0xd0);g.rd(27,6);g.run();
        check(!g.s.reg[19][0],"matching atomic store manufactured Lr");
    }
    // External loss must also vector an interrupt on a non-channel instruction.
    W saved=g.s.pc;g.store(other+4,7);
    for(unsigned j=0;j<4;++j) g.s.ls[j]=uint8_t(((0xdu<<21)|(15<<7)|18)>>(24-8*j)); // rdsrr0
    g.emit(0x201u<<21);g.s.interrupts_enabled=true;g.s.step(&g.p);
    check(!g.s.interrupts_enabled && g.s.pc==4 && g.s.reg[18][0]==saved,
          "reservation loss did not interrupt guest compute");
    std::cout<<"PPU store, peer DMA, reacquire, ACK and interrupt delivery passed\n";
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
