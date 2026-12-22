#include "spu/SPU.hpp"
#include <iostream>
namespace {
using U=uint32_t;
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
struct Program {
    nova::Ppu p{4096};nova::Spu s;U end{},temp=48;
    void emit(U op) {for(U i=0;i<4;++i)s.ls.at(end++)=uint8_t(op>>(24-8*i));}
    void wr(U ch,U v){s.reg[temp][0]=v;emit((0x10du<<21)|(ch<<7)|temp++);}
    void rd(U ch,U reg){emit((0xdu<<21)|(ch<<7)|reg);}
    void count(U ch,U reg){emit((0xfu<<21)|(ch<<7)|reg);}
    void wait_request(U reg){count(23,reg);emit((0x100u<<21)|(0xffffu<<7)|reg);} // brz back to rchcnt
    void run(){for(unsigned i=0;i<100 && s.pc<end && !s.stopped;i++)s.step(&p);}
};
}
int main() try {
    Program g;auto& s=g.s;
    s.store_quad(0x1000,{0x80000010,0x200,16,0x210});s.store_quad(0x1800,{7,8,9,10});
    g.wr(1,1);g.wr(16,0x1800);g.wr(18,0x1000);g.wr(19,16);g.wr(20,1);g.wr(21,0x24);
    g.wr(22,2);g.wr(23,2);g.count(23,3);g.count(24,4);g.run();
    check(s.reg[3][0]==1 && !s.reg[4][0],"pending conditional request was not accepted");
    // Published cancellation sequence: IMMEDIATE, poll WR-channel count, read RD-channel.
    g.wr(22,10);g.wr(23,0);g.wait_request(5);g.rd(24,6);g.rd(0,7);g.wr(2,1);g.run();
    check(s.pc==g.end && s.reg[5][0]==1 && s.reg[6][0]==8 && s.reg[7][0]==1,
          "documented immediate/poll/read sequence spun forever or returned stale status");
    g.wr(26,1);g.count(24,8);g.count(0,9);g.run();
    check(!s.reg[8][0] && !s.reg[9][0],"canceled conditional resurrected after old tag ACK");

    // Race: original condition was already true when cancellation arrived.
    g.wr(22,16);g.wr(23,2);g.count(24,10);g.rd(0,11);g.wr(2,1);
    g.wr(22,2);g.wr(23,0);g.wait_request(12);g.count(0,13);g.rd(24,14);g.run();
    check(s.pc==g.end && s.reg[10][0]==1 && s.reg[11][0]==1 && !s.reg[13][0] &&
          s.reg[14][0]==2,"immediate update blocked on unread result or fabricated another Tg edge");
    g.wr(22,0);g.wr(23,0);g.wait_request(15);g.rd(24,16);g.rd(0,17);
    g.wr(28,42);g.emit(0);g.run();
    check(s.stopped && s.outbox==42 && !s.reg[16][0] && s.reg[17][0]==1,"zero-valued fresh reply did not rearm Tg");
    std::cout<<"SPU IBM tag cancellation loop exited 42; races, read counts, and Tg edges passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
