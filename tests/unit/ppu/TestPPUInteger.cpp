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
}
