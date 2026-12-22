#include "spu/SPU.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

using W=uint32_t;
static void put(nova::Spu& s,W at,W op) {
    for(unsigned i=0;i<4;++i) s.ls[at+i]=uint8_t(op>>(24-i*8));
}
static W rr(W op,unsigned rt,unsigned ra,unsigned rb) {
    return (op<<21)|(rb<<14)|(ra<<7)|rt;
}
static W ai(unsigned rt,unsigned ra,int imm) {
    return (0x1cu<<24)|((unsigned(imm)&1023)<<14)|(ra<<7)|rt;
}
int main() {
    nova::Spu s;
    // Stream 4x32-bit vertices through the unprotected 64 KiB region at
    // 0x20000: LQX, AI, STQX, AI, AND, AI, BRNZ. Distinct words detect
    // wrong endian, bad addressing or an omitted iteration.
    const W code[]={rr(0x1c4,3,1,5),ai(3,3,1),rr(0x144,3,1,5),ai(5,5,16),
        rr(0xc1,5,5,6),ai(2,2,-1),(0x108u<<21)|(0xfffau<<7)|2,42};
    for(unsigned i=0;i<8;++i) put(s,i*4,code[i]);
    constexpr W base=0x20000,words=16384,passes=24;
    std::array<double,9> times{};
    for(auto& ms:times) {
        for(W i=0;i<words;++i) put(s,base+4*i,0x12ffed35u+i);
        s.reg[1].fill(base);s.reg[2].fill(words/4*passes);s.reg[5].fill(0);s.reg[6].fill(0xfff0);
        s.pc=0;s.stopped=false;
        auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<(words/4)*passes*7+1;++i) s.step();
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(!s.stopped || s.stop_code!=42 || s.reg[2][0]) return 1;
        for(W i=0;i<words;++i)
            if(s.word(base+4*i)!=0x12ffed35u+i+passes) return 2;
    }
    std::sort(times.begin(),times.end());
    std::cout<<"688129 SPU instructions, 64 KiB LS, median "<<times[4]<<" ms\n";
}
