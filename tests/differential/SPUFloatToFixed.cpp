#include "spu/SPU.hpp"
#include <cmath>
#include <iostream>
using W=uint32_t;
using Quad=nova::Spu::Quad;
static void put(nova::Spu& s,unsigned at,W op) {
    for(unsigned i=0;i<4;++i) s.ls[at+i]=uint8_t(op>>(24-8*i));
}
static W reference(W bits,unsigned scale,bool uns) {
    int e=(bits>>23)&255;
    if(!e) return 0;
    double v=std::ldexp(double((bits&0x7fffff)|0x800000),e-150+int(scale));
    if(bits>>31) v=-v;
    if(uns) return v<=0?0:v>=4294967295.?UINT32_MAX:W(v);
    return v<=-2147483648.?0x80000000u:v>=2147483647.?0x7fffffffu:W(int32_t(v));
}
int main() {
    nova::Spu s; unsigned lanes=0;
    auto run=[&](bool uns,unsigned scale,unsigned dst,Quad input) {
        s.pc=0;s.reg[1]=input;
        unsigned encoded=173-scale;
        put(s,0,((uns?0x1d9u:0x1d8u)<<22)|(encoded<<14)|(1<<7)|dst);
        s.step();
        for(unsigned i=0;i<4;++i) {
            W expected=reference(input[i],scale,uns);
            if(s.reg[dst][i]!=expected) {
                std::cerr<<"scale="<<scale<<" unsigned="<<uns<<" lane="<<i<<std::hex
                    <<" source="<<input[i]<<" got="<<s.reg[dst][i]<<" expected="<<expected<<'\n';
                return false;
            }
            ++lanes;
        }
        return true;
    };
    try {
        // Probe sign, exponent transitions and fractional limits for every
        // legal scale, including the exact signed and unsigned saturation edges.
        for(bool uns:{false,true}) for(unsigned scale=0;scale<128;++scale)
            for(unsigned dst:{1u,2u}) for(unsigned exp=0;exp<256;++exp) {
                W anchor=exp<<23;
                if(!run(uns,scale,dst,{anchor,anchor|0x7fffffu,anchor|0x80000000u,
                                       anchor|0x807fffffu})) return 1;
                if(!run(uns,scale,dst,{anchor|1,anchor|0x400001,anchor|0x80000001u,
                                       anchor|0x80400001u})) return 2;
            }
        // For the 128 undefined scale encodings NOVA chooses a zero vector.
        for(unsigned raw=0;raw<256;++raw) if(raw<46 || raw>173) {
            s.pc=0; s.reg[1].fill(UINT32_MAX); s.reg[2].fill(UINT32_MAX);
            put(s,0,(0x1d8u<<22)|(raw<<14)|(1<<7)|2); s.step();
            if(s.reg[2]!=Quad{}) return 5;
        }
        // Guest: convert +2.625 to Q4, write integer 42 to SPU_WrOutMbox.
        s.pc=0; s.reg[1][0]=0x40280000;
        put(s,0,(0x1d8u<<22)|(169<<14)|(1<<7)|2);
        put(s,4,(0x10du<<21)|(28<<7)|2);
        s.step();s.step();if(s.outbox!=42u) return 3;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 4; }
    std::cout<<lanes<<" SPU extended-single/fixed-point conversion lanes and mailbox passed\n";
}
