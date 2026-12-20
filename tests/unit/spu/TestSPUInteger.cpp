#include "spu/SPU.hpp"
int main() {
    nova::Spu s;
    auto run=[&](uint32_t opcode) {
        for(unsigned i=0;i<4;i++) s.ls[s.pc+i]=uint8_t(opcode>>(24-8*i));
        s.step();
    };
    auto immediate=[&](uint32_t code,unsigned t,unsigned value){
        run((code<<21)|(value<<7)|t);
    };
    immediate(0x210,1,0x3fe80);
    if(s.reg[1][0]!=0x3fe80 || s.reg[1][3]!=0x3fe80) return 1;
    immediate(0x208,2,0x1234);
    immediate(0x304,2,0x5678);
    if(s.reg[2][0]!=0x12345678) return 2;
    immediate(0x104,2,0x100);
    immediate(0x184,4,0x100);
    if(s.word(1024)!=0x12345678 || s.reg[4]!=s.reg[2]) return 3;
    immediate(0x198,5,3);
    if(s.pc!=32 || s.reg[5][0]!=24) return 4;
    run((0x1a8u<<21)|(5<<7));
    if(s.pc!=24) return 5;
    run((0x1f6u<<21)|(8<<14)|(1<<7)|6);
    if(s.reg[6][2]!=0x00010203 || s.reg[6][0]!=0x10111213) return 6;
    s.reg[7]={0,1,2,3};
    run((0x580u<<21)|(7<<21)|(7<<14)|(2<<7)|6);
    if(s.reg[7]!=nova::Spu::Quad{0,1,0x12345678,3}) return 7;
    s.reg[6].fill(0x80c0e01f);
    run((0x580u<<21)|(6<<21)|(7<<14)|(2<<7)|6);
    if(s.reg[6][0]!=0x00ff8003) return 8;
    run((0x7bu<<21)|(32<<14)|(2<<7)|3);
    if(s.reg[3][0]!=0) return 9;
    run((0x3e0u<<21)|(0<<14)|(3<<7)|3);
    if(s.reg[3][0]!=UINT32_MAX) return 10;
    s.reg[9][0]=0x80000000;
    run((0xe8u<<21)|(1023<<14)|(9<<7)|9);
    if(s.reg[9][0]!=0x7fffffff) return 11;
    run((0x270u<<21)|(9<<7)|9);
    if(s.reg[9][0]!=0xff000000) return 12;
    s.reg[9]={0x80000000,0x60000000,0x20000000,0x10000000};
    run((0x1f8u<<21)|(2<<14)|(9<<7)|9);
    if(s.reg[9]!=nova::Spu::Quad{1,0x80000000,0x80000000,0x40000002}) return 13;
    s.reg[10][0]=6;
    run((0x1d4u<<21)|(10<<14)|(9<<7)|10);
    if(s.reg[10][1]!=0x14151603) return 14;
    auto rr=[&](unsigned code,unsigned a,unsigned b,unsigned dst) {
        run((code<<21)|(b<<14)|(a<<7)|dst);
    };
    s.reg[11]={0,0x80000000,0xffffffff,123};
    rr(0x2a6,11,0,11);
    if(s.reg[11]!=nova::Spu::Quad{UINT32_MAX,0x80000000,0,123}) return 15;
    s.reg[11][0]=0x0180fe7f;
    rr(0x2b6,11,0,11);
    if(s.reg[11][0]!=0xff80007f) return 16;
    rr(0x7e,11,127,11);
    if(s.reg[11][0]!=0xffc0003f) return 17;
    s.reg[11].fill(UINT32_MAX);s.reg[12].fill(0);s.reg[13].fill(1);
    rr(0x342,11,12,13);
    if(s.reg[13][0]!=1) return 18;
    rr(0x340,11,12,13);
    if(s.reg[13][0]) return 19;
    rr(0x343,12,12,13);
    if(s.reg[13][0]) return 20;
    rr(0x2c1,11,12,11);
    if(s.reg[11][0]!=UINT32_MAX) return 21;
    rr(0x258,11,12,0); // signed -1 is below zero
    try { rr(0x2d8,11,12,0);return 22; } catch(const std::runtime_error&) {}
    try { rr(0x3ff,11,127,0);return 23; } catch(const std::runtime_error&) {}
    rr(0x3ff,12,127,0);
    s.reg[11].fill(0xfffe8000);s.reg[12].fill(0x00030004);
    rr(0x3c5,11,12,13);
    if(s.reg[13][0]!=0xfff80000) return 24;
    rr(0x3c6,11,12,13);
    if(s.reg[13][0]!=0xfffffffa) return 25;
    rr(0x346,11,12,13);
    if(s.reg[13][0]!=0xfffffff4) return 26;
    rr(0x3ce,11,12,13);
    if(s.reg[13][0]!=65534*3) return 27;
    rr(0x34e,11,12,13);
    if(s.reg[13][0]!=65534*6) return 28;
    rr(0x3c7,11,12,13);
    if(s.reg[13][0]!=0xfffffffe) return 29;
    rr(0x600|11,11,12,13);
    if(s.reg[11][0]!=0xfffdfffe) return 30;
}
