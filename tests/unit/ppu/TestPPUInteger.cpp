#include "cpu/ppu/PPU.hpp"
#include <iostream>
#define CHECK(expr) do { if (!(expr)) { std::cerr << #expr << '\n'; return 1; } } while (0)

int main() {
    nova::Ppu c(64);
    c.store(60, 0x81234567);
    CHECK(c.memory[60] == 0x81 && c.memory[63] == 0x67);
    c.gpr[0] = 17;
    c.store(0, 0x3860ffff); // li r3,-1
    c.store(4, 0x3c80ffff); // lis r4,-1
    c.store(8, 0x60858000); // ori r5,r4,0x8000
    c.store(12, 0x80c0003c); // lwz r6,60(0)
    c.store(16, 0x4bfffffd); // bl -4
    c.step();
    CHECK(c.gpr[3] == ~0ULL);
    c.step();
    CHECK(c.gpr[4] == 0xffffffffffff0000ULL);
    c.step();
    CHECK(c.gpr[5] == 0xffffffffffff8000ULL);
    c.step();
    CHECK(c.gpr[6] == 0x81234567ULL);
    c.step();
    CHECK(c.pc == 12 && c.lr == 20);
    c.store(12, 0x4800001a); // ba 24
    c.step();
    CHECK(c.pc == 24 && c.lr == 20);
    try { c.step(); return 1; } catch (const std::runtime_error&) {}
    CHECK(c.pc == 24);
    try { c.store(61, 0); return 1; } catch (const std::out_of_range&) {}
    CHECK(c.load(60) == 0x81234567);
    try { c.load(~0ULL); return 1; } catch (const std::out_of_range&) {}
    c.pc = 0;
    c.ctr = 3;
    c.gpr[3] = 0;
    c.store(0, 0x38630001); // addi r3,r3,1
    c.store(4, 0x4200fffc); // bdnz -4
    c.store(8, 0x2c030003); // cmpwi r3,3
    c.store(12, 0x41820008); // beq +8
    c.store(20, 0x4e800020); // blr
    c.lr = 32;
    for (int i=0; i<9; ++i) c.step();
    CHECK(c.pc == 32 && c.ctr == 0 && c.gpr[3] == 3 && c.cr == 0x20000000);
    c.pc=0;
    c.gpr[1]=64;
    c.lr=0x123456789abcdef0ULL;
    c.store(0,0x7c0802a6); // mflr r0
    c.store(4,0xf801fff1); // stdu r0,-16(r1)
    c.store(8,0xe8810000); // ld r4,0(r1)
    c.store(12,0x7c8903a6); // mtctr r4
    c.store(16,0x7ca32214); // add r5,r3,r4
    for(int i=0;i<5;i++) c.step();
    CHECK(c.gpr[1]==48 && c.ctr==c.lr && c.gpr[5]==c.lr+3);
    c.pc=0;
    c.gpr[2]=0;
    c.store(0,0x64421234);
    c.store(4,0x60425678);
    c.step(); c.step();
    CHECK(c.gpr[2]==0x12345678);
    c.gpr[8]=0x123456789abcdef0ULL;
    c.store(8,0x79040020);
    c.step();
    CHECK(c.gpr[4]==0x9abcdef0);
    c.pc=0;
    c.gpr[6]=uint32_t(-7);
    c.store(0,(31u<<26)|(6<<21)|(7<<16)|(2<<11)|(824<<1));
    c.store(4,(31u<<26)|(8<<21)|(7<<16)|(202<<1));
    c.step();
    CHECK(c.carry && c.gpr[7]==uint64_t(-2));
    c.step();
    CHECK(!c.carry && c.gpr[8]==UINT64_MAX);
    c.store(8,(13u<<26)|(8<<21)|(8<<16)|1);
    c.step();
    CHECK(c.gpr[8]==0 && c.carry && (c.cr>>28)==2);
    c.gpr[6]=uint64_t(-17); c.gpr[7]=4;
    c.store(12,(31u<<26)|(8<<21)|(6<<16)|(7<<11)|(459<<1));
    c.store(16,(31u<<26)|(9<<21)|(6<<16)|(7<<11)|(491<<1));
    c.step(); c.step();
    CHECK(c.gpr[8]==uint32_t(-17)/4 && c.gpr[9]==uint64_t(-4));
    c.cr=0xa1b2c3d4;
    c.store(20,(19u<<26)|(12<<21)|(4<<16));
    c.step();
    CHECK(c.cr==0xa1b1c3d4);
    c.fpr[1]=std::bit_cast<double>(int64_t(-15));
    c.fpr[2]=0.5;
    c.store(24,(63u<<26)|(1<<21)|(1<<11)|(846<<1));
    c.store(28,(59u<<26)|(3<<21)|(1<<16)|(2<<6)|(25<<1));
    c.store(32,(63u<<26)|(4<<21)|(3<<11)|(15<<1));
    c.step(); c.step(); c.step();
    CHECK(c.fpr[1]==-15 && c.fpr[3]==-7.5);
    CHECK(int32_t(std::bit_cast<uint64_t>(c.fpr[4]))==-7);
    c.gpr[1]=UINT64_MAX; c.gpr[2]=UINT64_MAX;
    c.store(36,(31u<<26)|(3<<21)|(1<<16)|(2<<11)|(9<<1));
    c.store(40,(31u<<26)|(4<<21)|(1<<16)|(2<<11)|(73<<1));
    c.step(); c.step();
    CHECK(c.gpr[3]==UINT64_MAX-1 && c.gpr[4]==0);
    c.store(44,(31u<<26)|(5<<21)|(1<<16)|(2<<11)|(40<<1)|1);
    c.store(48,(31u<<26)|(1<<21)|(6<<16)|(2<<11)|(28<<1)|1);
    c.step();
    CHECK(c.gpr[5]==0 && c.cr>>28==2);
    c.step();
    CHECK(c.gpr[6]==UINT64_MAX && c.cr>>28==8);
    c.pc=0;
    c.gpr[1]=64;c.gpr[2]=uint64_t(-8);
    c.store(0,(31u<<26)|(1<<21)|(1<<16)|(2<<11)|(181<<1));
    c.step();
    CHECK(c.gpr[1]==56 && c.load(60)==64);
    c.gpr[2]=4;
    c.store(4,(31u<<26)|(3<<21)|(1<<16)|(2<<11)|(534<<1));
    c.step();
    CHECK(c.gpr[3]==0x40000000);
    for(unsigned mode=0;mode<8;mode++) {
        c.pc=0;
        c.gpr[1]=32;c.gpr[2]=8;
        c.store(40,(mode&2)?0xc0040000:0xc0200000);
        c.store(44,0);
        c.fpr[3]=3.5;
        c.store(0,(31u<<26)|(3<<21)|(1<<16)|(2<<11)|((535+32*mode)<<1));
        c.step();
        CHECK(c.gpr[1]==(mode&1?40:32));
        if(mode&4) CHECK(c.load(40)==(mode&2?0x400c0000:0x40600000));
        else CHECK(c.fpr[3]==-2.5);
    }
    c.pc=0;c.gpr[1]=52;
    c.store(0,(31u<<26)|(3<<21)|(1<<16)|(2<<11)|(631<<1));
    try {c.step();return 11;} catch(const std::out_of_range&) {}
    CHECK(c.gpr[1]==52);
}
