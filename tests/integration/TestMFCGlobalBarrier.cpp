#include "spu/SPU.hpp"
#include <iostream>
namespace {
using U=uint32_t;
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
struct Guest {
    nova::Ppu p{8192};nova::Spu s;
    U op(U kind,U ch,U v=0){
        s.reg[3][0]=v;const U ins=(kind<<21)|(ch<<7)|3;
        for(U i=0;i<4;++i)s.ls[s.pc+i]=uint8_t(ins>>(24-i*8));
        s.step(&p);return s.reg[3][0];
    }
    void wr(U ch,U v){op(0x10d,ch,v);check(!s.waiting,"unexpected WRCH stall");}
    U rd(U ch){U v=op(0xd,ch);check(!s.waiting,"unexpected RDCH stall");return v;}
    U cnt(U ch){return op(0xf,ch);}
    void issue(U cmd,U tag,U local=0,U addr=0,U n=0){
        wr(16,local);wr(18,addr);wr(19,n);wr(20,tag);wr(21,cmd);
    }
    void list(U index,U tag) {
        const U local=0x1800+0x100*index,ptr=0x1000+16*index,ea=0x200+0x100*index;
        s.store_quad(ptr,{0x80000010,ea,16,ea+16});s.store_quad(local,{11+index,0,0,0});
        s.store_quad(local+16,{111+index,0,0,0});issue(0x24,tag,local,ptr,16);
    }
};
void tag_sync(U cmd) {
    Guest h;h.s.store_quad(0x1f00,{42,2,3,4});h.list(0,1);
    h.wr(17,0x1111);h.issue(cmd,1);h.wr(17,0); // SYNC and EIEIO do not use an EA
    h.issue(0x20,1,0x1f00,0x650,16);h.issue(0x20,2,0x1f00,0x660,16);
    check(!h.p.load(0x650) && h.p.load(0x660)==42 && h.cnt(21)==13,
          "tag synchronization either became global or allowed younger same-tag PUT");
    h.wr(22,6);h.wr(23,0);check(h.rd(24)==4,"tag-specific immediate status incorrect");
    h.wr(22,2);h.wr(23,2);check(!h.cnt(24),"tag synchronization retired too early");
    h.wr(26,1);
    check(h.rd(24)==2 && h.p.load(0x210)==111 && h.p.load(0x650)==42 && h.cnt(21)==16,
          "tag synchronization did not retire or publish the queued store");
    h.issue(cmd,7);h.wr(22,128);h.wr(23,2);check(h.rd(24)==128,"idle tag sync did not retire");
}
}
int main() try {
    Guest g;auto& p=g.p;
    g.s.store_quad(0x1f00,{0xabcd1234,0,0,0});
    g.list(0,1);g.list(1,2);
    g.issue(0xc0,3); // global, despite carrying a tag for completion
    g.issue(0x20,4,0x1f00,0x600,16);
    g.list(2,5);g.issue(0xc0,6);g.issue(0x20,7,0x1f00,0x610,16);
    check(p.load(0x200)==11 && p.load(0x300)==12 && !p.load(0x400) &&
          !p.load(0x600) && !p.load(0x610) && g.cnt(21)==9,"barrier allowed younger work to start");
    g.wr(22,0x1fe);g.wr(23,0);check(g.rd(24)==0x100,"tag query ignored commands waiting behind barriers");
    g.wr(22,(1<<3)|(1<<4));g.wr(23,2);check(!g.cnt(24),"barrier/tag4 completed early");
    g.issue(0xd0,0,0x4000,0x800,0);check(g.rd(27)==4 && g.cnt(21)==9,"immediate atomic serialized by BARRIER");
    // Occupy every remaining slot with tagged descriptors held after barrier #2.
    for(U i=0;i<9;i++)g.issue(0x20,7,0x1f00,0x900+16*i,16);
    check(!g.cnt(21),"held commands missing from shared queue");
    g.wr(1,8);g.wr(2,8);g.wr(26,1);
    check(g.cnt(21)==1 && g.rd(0)==8 && !g.cnt(24) && !p.load(0x600) && !p.load(0x400),
          "one old tag incorrectly released all barrier-held commands");
    g.wr(26,2);
    check(g.rd(24)==((1<<3)|(1<<4)) && p.load(0x210)==111 && p.load(0x310)==112 &&
          p.load(0x600)==0xabcd1234 && p.load(0x400)==13 && !p.load(0x410) &&
          !p.load(0x610) && !p.load(0x900) && g.cnt(21)==4,
          "first barrier did not retire correctly or second allowed a younger write");
    // Test specifically PUTQLLUC through the global queue: no early release.
    g.issue(0xb8,9,0x4000,0x1000,0);
    auto ticket=p.reservations.reserve(0x1000,p.memory);
    g.wr(22,(1<<5)|(1<<6)|(1<<7)|(1<<9));g.wr(23,2);
    check(!g.cnt(24) && ticket->valid,"second barrier reported completion too soon");
    g.wr(26,5);
    check(p.load(0x410)==113 && p.load(0x610)==0xabcd1234 && g.rd(24)==((1<<5)|(1<<6)|(1<<7)|(1<<9))
          && !ticket->valid && g.cnt(21)==16,"second barrier did not drain all held tags");
    for(U i=0;i<9;i++)check(p.load(0x900+i*16)==0xabcd1234,"lost held descriptor");
    g.wr(17,0xdead);g.issue(0xc0,8);g.wr(17,0); // BARRIER has no effective address
    g.wr(22,1<<8);g.wr(23,2);
    check(g.rd(24)==(1<<8) && g.cnt(21)==16,"barrier on idle queue must retire immediately");
    tag_sync(0xc8);tag_sync(0xcc);
    std::cout<<"tag SYNC/EIEIO, two MFC global barriers, independent immediate atomic, full queue and tag waits passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
