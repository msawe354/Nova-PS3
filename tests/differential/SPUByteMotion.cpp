#include "spu/SPU.hpp"
#include "spu/interpreter/ShuffleBytes.hpp"
#include <algorithm>
#include <iostream>

namespace {
using U=uint32_t;
using B=std::array<uint8_t,16>;
using Q=nova::Spu::Quad;
Q pack(const B& b){Q q{};for(U i=0;i<16;i++)q[i/4]=q[i/4]*256+b[i];return q;}
B unpack(Q q){B b{};for(U i=0;i<4;i++)for(int j=3;j>=0;--j){b[4*i+j]=uint8_t(q[i]);q[i]/=256;}return b;}
B step(B a,U kind,U count) {
    U n=kind==0?count%16:kind==1?(0u-count)%32:count%32;
    while(n--){
        uint8_t carry=kind==0?a.front():0;
        if(kind==1){for(auto& v:a)std::swap(v,carry);}
        else for(auto i=a.rbegin();i!=a.rend();++i)std::swap(*i,carry);
    }
    return a;
}
}
int main() try{
    using Motion=nova::spu_shuffle::Motion;
    nova::Spu s;U rng=0x98310261,count=0;
    auto next=[&]{rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
    constexpr std::array<U,3>bases{0x1dc,0x1fc,0x1cc},codes{0,1,3};
    for(U form=0;form<3;form++)for(U k=0;k<3;k++)for(U raw=0;raw<(form==1?128u:256u);raw++)for(U alias=0;alias<4;alias++){
        const U ra=5,rb=alias==3?5:7,rt=alias==0?9:alias==1?ra:rb;
        for(U j=0;j<4;j++){s.reg[ra][j]=next();s.reg[rb][j]=next();}
        s.reg[rb][0]=(next()&~255u)|raw;
        const U n=form==1?raw:form==2?s.reg[rb][0]/8:s.reg[rb][0];
        auto expect=pack(step(unpack(s.reg[ra]),k,n));
        if(nova::spu_shuffle::motion_portable(s.reg[ra],static_cast<Motion>(k),n)!=expect)return 2;
        const U op=((bases[form]+codes[k])<<21)|((form==1?raw:rb)<<14)|(ra<<7)|rt;
        for(U j=0;j<4;j++)s.ls[j]=uint8_t(op>>(24-8*j));
        s.pc=0;s.step();if(s.pc!=4 || s.reg[rt]!=expect)return 3;
        ++count;
    }
    std::cout<<count<<" guest byte motion vectors plus portable implementation matched byte-serial oracle\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
