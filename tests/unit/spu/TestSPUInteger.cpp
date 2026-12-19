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
}
