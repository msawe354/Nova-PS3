#include "kernel/LV2Kernel.hpp"
#include <iostream>

namespace {
using W=uint32_t;
void check(bool value,const char* why) {if(!value) throw std::runtime_error(why);}
}
int main() try {
    nova::Ppu p(4096); nova::Lv2 lv;
    auto call=[&](W nr,W id,W arg) {
        p.gpr[11]=nr;p.gpr[3]=id;p.gpr[4]=arg;lv.dispatch(p);return p.gpr[3];
    };
    check(!call(169,2,2) && !call(160,0x180,0) && !call(160,0x184,0),"raw allocations failed");
    auto& s=*lv.raw[0];
    constexpr W raw=0xe0000000u,le=0x80,me=0x40;W end=0;
    auto emit=[&](W x){p.store(raw+end,x);end+=4;};
    auto wr=[&](W ch,W val){emit((0x210u<<21)|(val<<7)|3);emit((0x10du<<21)|(ch<<7)|3);};
    auto rd=[&](W ch,W reg){emit((0xdu<<21)|(ch<<7)|reg);};
    auto count=[&](W ch,W reg){emit((0xfu<<21)|(ch<<7)|reg);};
    auto run=[&]{for(unsigned i=0;i<64 && s.pc<end;++i){s.tick(&p);if(s.waiting) break;}};
    auto read_port=[&](W address) { // original PPU lwz r5,0(r4)
        p.gpr[4]=address;p.pc=0;p.store(0,(32u<<26)|(5u<<21)|(4u<<16));p.step();return p.gpr[5];
    };
    p.store(raw+0x4401c,1);
    wr(2,le|me);wr(1,le);wr(28,41);wr(30,17);count(28,7);count(30,8);
    auto wait=end;rd(0,9);run();
    check(s.waiting && s.pc==wait && !s.reg[7][0] && !s.reg[8][0],"full mailbox must not imply availability");
    p.store(0x190,0xfeed1234);
    check(call(163,1,0x190) && call(163,0,4096) && p.load(0x190)==0xfeed1234 &&
          s.interrupt==17,"empty peer/invalid output changed pending interrupt");
    check(!call(163,0,0x190) && p.load(0x190)==17,"failed to drain interrupt mailbox through LV2");
    run();check(s.waiting && s.pc==wait,"masked Me incorrectly woke a Le waiter");
    check(read_port(raw+0x44004)==41,"PPU received wrong normal mailbox word");run();
    check(!s.waiting && s.pc==end && s.reg[9][0]==le,"PPU read did not wake SPU on Le");
    count(28,10);count(30,11);wr(2,le);count(0,12);wr(1,le|me);rd(0,13);wr(2,me);count(0,14);run();
    check(s.reg[10][0]==1 && s.reg[11][0]==1 && !s.reg[12][0] && s.reg[13][0]==me &&
          !s.reg[14][0],"wrong count, lost masked Me, or independent ACK failed");
    check(call(163,0,0x190),"empty interrupt read unexpectedly succeeded");
    bool empty=false;
    try {read_port(raw+0x44004);} catch(const std::runtime_error&) {empty=true;}
    count(0,15);run();check(empty && !s.reg[15][0],"empty reads raised availability");
    wr(28,0);wr(30,0);run();
    check(read_port(raw+0x44004)==0 && !call(163,0,0x190) && !p.load(0x190),"zero-valued mailbox lost");
    rd(0,16);wr(2,le|me);count(0,17);run();
    check(s.reg[16][0]==(le|me) && !s.reg[17][0],"second full-to-empty edges were not rearmed");
    std::cout<<"raw SPU/PPU mailbox handoff: Le/Me wake, masking, ACK, repeated edges passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
