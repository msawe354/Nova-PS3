#include "spu/SPU.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

namespace {
using U=uint32_t;
using Q=nova::Spu::Quad;
constexpr U body=128,rounds=4096;
constexpr std::array<U,3> bases{0x1dc,0x1fc,0x1cc},kinds{0,1,3};
void put(nova::Spu& s,U at,U op){for(U i=0;i<4;i++)s.ls[at+i]=uint8_t(op>>(24-8*i));}
struct Ins {U opcode,rt,ra,rb,n;};
Ins decode(U j) {
    U move=j%3,form=(j/3)%3,rt=8+j%8,ra=(j%4==0?16+j%7:8+(j+7)%8);
    U rb=form==1?(j*13)%128:24+(j%8);
    return {bases[form]+kinds[move],rt,ra,rb,form};
}
Q reference(Q q,U op,U n) {
    std::array<uint8_t,16>b{};
    for(U i=0;i<16;i++)b[i]=uint8_t(q[i/4]>>(24-8*(i%4)));
    if(op%4==0)std::rotate(b.begin(),b.begin()+n%16,b.end());
    else for(U k=op%4==1?(0u-n)%32:n%32;k>0;--k){
        if(op%4==1){std::shift_right(b.begin(),b.end(),1);b.front()=0;}
        else{std::shift_left(b.begin(),b.end(),1);b.back()=0;}
    }
    Q r{};for(U i=0;i<16;i++)r[i/4]=r[i/4]*256+b[i];return r;
}
}
int main() {
    nova::Spu s;auto init=s.reg;U state=0x27380541;
    for(auto& reg:init)for(auto& lane:reg){state^=state<<13;state^=state>>17;state^=state<<5;lane=state;}
    for(U j=0;j<body;++j){
        const auto d=decode(j);put(s,4*j,(d.opcode<<21)|(d.rb<<14)|(d.ra<<7)|d.rt);
    }
    put(s,4*body,(0x1cu<<24)|(1023u<<14)|(40<<7)|40);
    put(s,4*(body+1),(0x108u<<21)|(U(uint16_t(-int(body+1)))<<7)|40);
    put(s,4*(body+2),42);
    auto expect=init;
    for(U i=0;i<rounds;i++)for(U j=0;j<body;j++){
        auto d=decode(j);U n=d.n==1?d.rb:expect[d.rb][0];if(d.n==2)n/=8;
        expect[d.rt]=reference(expect[d.ra],d.opcode,n);
    }
    std::array<double,7> times{};
    for(auto& ms:times){
        s.reg=init;s.reg[40].fill(rounds);s.pc=0;s.stopped=false;
        auto start=std::chrono::steady_clock::now();
        for(U i=0;i<(body+2)*rounds+1;i++)s.step();
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(!s.stopped || s.stop_code!=42 || s.reg[40][0] || !std::equal(s.reg.begin()+8,s.reg.begin()+16,expect.begin()+8))return 1;
    }
    std::sort(times.begin(),times.end());
    std::cout<<body*rounds<<" guest byte rotates/shifts, median "<<times[3]<<" ms; register oracle matched\n";
}
