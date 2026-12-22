#include "spu/SPU.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
using U=uint32_t;
using Q=nova::Spu::Quad;
constexpr U body=128,rounds=4096;
void put(nova::Spu& s,U at,U op){for(U i=0;i<4;i++)s.ls[at+i]=uint8_t(op>>(24-8*i));}
Q reference(Q a,Q b,Q c) {
    Q out={};
    for(U i=0;i<16;++i){
        U sel=uint8_t(c[i/4]>>(24-8*(i%4))),n=sel&15;
        U v=sel<128?uint8_t((sel&16?b:a)[n/4]>>(24-8*(n%4))):sel<192?0:sel<224?255:128;
        out[i/4]|=v<<(24-8*(i%4));
    }
    return out;
}
int main(){
    nova::Spu s;auto init=s.reg;
    uint32_t state=0x13245768;
    for(auto& reg:init)for(auto& lane:reg){state^=state<<13;state^=state>>17;state^=state<<5;lane=state;}
    for(U j=0;j<body;++j){
        U rt=8+(j&7),ra=8+((j+7)&7),rb=16+((j>>2)&7),rc=24+((j>>4)&7);
        put(s,4*j,(0x580u<<21)|(rt<<21)|(rb<<14)|(ra<<7)|rc);
    }
    put(s,4*body,(0x1cu<<24)|(1023u<<14)|(40<<7)|40); // ai count,-1
    put(s,4*(body+1),(0x108u<<21)|(uint32_t(uint16_t(-int(body+1)))<<7)|40); // brnz loop
    put(s,4*(body+2),42);
    auto expect=init;
    for(U i=0;i<rounds;i++)for(U j=0;j<body;j++) {
        U rt=8+(j&7),ra=8+((j+7)&7),rb=16+((j>>2)&7),rc=24+((j>>4)&7);
        expect[rt]=reference(expect[ra],expect[rb],expect[rc]);
    }
    std::array<double,7> times{};
    for(auto& ms:times){
        s.reg=init;s.reg[40].fill(rounds);s.pc=0;s.stopped=false;
        auto start=std::chrono::steady_clock::now();
        for(U i=0;i<(body+2)*rounds+1;i++)s.step();
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(!s.stopped || s.stop_code!=42 || s.reg[40][0] ||
            !std::equal(s.reg.begin()+8,s.reg.begin()+16,expect.begin()+8))return 1;
    }
    std::sort(times.begin(),times.end());
    std::cout<<body*rounds<<" guest SHUFB, interpreter median "<<times[times.size()/2]<<" ms; register oracle matched\n";
}
