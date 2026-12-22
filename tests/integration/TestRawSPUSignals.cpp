#include "kernel/LV2Kernel.hpp"
#include <iostream>
using W=uint32_t;
namespace {
void check(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
}
int main() try {
    nova::Ppu p(4096); nova::Lv2 k;
    auto call=[&](W nr,W a,W b) {
        p.gpr[11]=nr;p.gpr[3]=a;p.gpr[4]=b;k.dispatch(p);return p.gpr[3];
    };
    check(!call(169,2,2) && !call(160,0x100,0) && !call(160,0x104,0) &&
          p.load(0x100)==0 && p.load(0x104)==1,"raw SPU allocation failed");
    constexpr W base=0xe0000000u,snr1=base+0x5400c,snr2=base+0x5c00c;
    constexpr W s1=0x200,s2=0x100;
    auto put=[&](W addr,W value) {
        p.gpr[1]=addr;p.gpr[2]=value;p.pc=0;
        p.store(0,(36u<<26)|(2<<21)|(1<<16));p.step(); // stw r2,0(r1)
    };
    auto& s=*k.raw[0];W end=0;
    auto emit=[&](W op) {p.store(base+end,op);end+=4;};
    auto wr=[&](W ch,W value) {emit((0x210u<<21)|(value<<7)|4);emit((0x10du<<21)|(ch<<7)|4);};
    auto rd=[&](W ch,W rt) {emit((0xdu<<21)|(ch<<7)|rt);};
    auto count=[&](W ch,W rt) {emit((0xfu<<21)|(ch<<7)|rt);};
    auto run=[&] {while(s.pc<end && !s.stopped){s.tick(&p);if(s.waiting)break;}};
    put(base+0x4401c,1);
    wr(1,s1|s2);count(3,8);W wait=end;rd(3,9);run();
    check(s.pc==wait && s.waiting && !s.reg[8][0],"empty SNR1 read should block");
    put(snr2+0x100000,0x8877);s.tick(&p); // unrelated SPU cannot satisfy read
    check(s.pc==wait && s.waiting,"signal delivered to wrong SPU");
    put(snr1,0x101);put(snr1,0x202);run(); // default overwrite
    count(3,10);rd(0,11);wr(2,s1);count(0,12);run();
    check(s.reg[9][0]==0x202 && !s.reg[10][0] && s.reg[11][0]==s1 && !s.reg[12][0],
          "overwrite, destructive data read or separate event ACK incorrect");
    p.store(0x108,0xdeadbeef);p.store(0x10c,0x76543210);
    check(!call(196,0,1) && !call(197,0,0x108) && p.load(0x108)==1 &&
          p.load(0x10c)==0x76543210,"raw configuration ABI must return exactly four bytes");
    check(call(196,0,4) && !call(197,0,0x108) && p.load(0x108)==1 && call(197,4,0x108),
          "invalid configuration altered the working SPU");
    put(snr1,1);put(snr1,4);put(snr2,8);
    count(3,13);count(4,14);rd(0,15);wr(2,s1|s2);run();
    put(snr1,2);put(snr2,0x40);count(0,16);rd(3,17);rd(4,18);count(4,19);run();
    check(s.reg[13][0]==1 && s.reg[14][0]==1 && s.reg[15][0]==(s1|s2) && !s.reg[16][0] &&
          s.reg[17][0]==7 && s.reg[18][0]==0x40 && !s.reg[19][0],"OR mode or duplicate edge incorrect");
    wr(1,0);run();check(!call(196,0,2),"set channel-two OR mode failed");
    put(snr2,0);count(4,20);count(0,21);wr(1,s2);rd(0,22);rd(4,23);wr(2,s2);run();
    check(s.reg[20][0]==1 && !s.reg[21][0] && s.reg[22][0]==s2 && !s.reg[23][0],
          "zero signal was lost or masked event did not persist");
    put(snr2,4);put(snr2,3);rd(4,24);run();
    check(s.reg[24][0]==7,"channel-two OR mode did not combine signals");
    std::cout<<"raw MMIO, configuration, both SPU signals, overwrite/OR, mask/ACK passed\n";
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
