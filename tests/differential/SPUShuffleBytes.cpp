#include "spu/SPU.hpp"
#include "spu/interpreter/ShuffleBytes.hpp"
#include <iostream>
namespace {
using Q=nova::Spu::Quad;
using B=std::array<uint8_t,16>;
Q pack(B b){
    Q q{};for(unsigned i=0;i<16;i++)q[i/4]=q[i/4]*256+b[i];return q;
}
B unpack(Q q){
    B b{};for(unsigned i=0;i<4;i++)for(int j=3;j>=0;--j){b[i*4+j]=uint8_t(q[i]);q[i]/=256;}
    return b;
}
B oracle(Q a,Q b,Q c){
    std::array<uint8_t,32> table;auto x=unpack(a),y=unpack(b),k=unpack(c);
    std::copy(x.begin(),x.end(),table.begin());std::copy(y.begin(),y.end(),table.begin()+16);
    for(auto& v:k){
        if(v<128) v=table[v%32];
        else if(v<192)v=0;else if(v<224)v=255;else v=128;
    }
    return k;
}
}
int main() try {
    nova::Spu s;uint32_t random=0x93a45872;unsigned cases=0;
    auto next=[&]{random^=random<<13;random^=random>>17;random^=random<<5;return uint8_t(random);};
    // Sweep 256 selectors in every position including the ignored selection bits.
    // RT may alias RA, RB or RC. Also cover colliding source/control registers.
    for(unsigned v=0;v<256;v++)for(unsigned shape=0;shape<8;shape++)for(unsigned dest=0;dest<4;dest++) {
        B a,b,c;for(unsigned i=0;i<16;i++){a[i]=next();b[i]=next();c[i]=uint8_t(v+37*i);}
        unsigned ra=1,rb=(shape&1)?1:2,rc=(shape&2)?rb:(shape&4)?ra:3;
        s.reg[ra]=pack(a);s.reg[rb]=pack(b);s.reg[rc]=pack(c);
        unsigned rt=std::array<unsigned,4>{ra,rb,rc,4}[dest];
        const auto expect=pack(oracle(s.reg[ra],s.reg[rb],s.reg[rc]));
        if(nova::spu_shuffle::portable(s.reg[ra],s.reg[rb],s.reg[rc])!=expect)return 2;
        uint32_t ins=(0x580u<<21)|(rt<<21)|(rb<<14)|(ra<<7)|rc;
        s.pc=0;for(unsigned j=0;j<4;j++)s.ls[j]=uint8_t(ins>>(24-8*j));s.step();
        if(s.pc!=4 || s.reg[rt]!=expect)return 3;
        ++cases;
    }
    std::cout<<cases<<" guest SHUFB vectors and scalar fallback matched byte-table oracle\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
