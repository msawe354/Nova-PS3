#include "spu/SPU.hpp"
#include <cmath>
#include <iostream>

using W=uint32_t;
using Quad=nova::Spu::Quad;
static void put(nova::Spu& s,W at,W ins) {
    for(unsigned j=0;j<4;++j) s.ls[at+j]=uint8_t(ins>>(24-8*j));
}
static W rr(W op,unsigned rt,unsigned ra=1,unsigned rb=2) {
    return (op<<21)|(rb<<14)|(ra<<7)|rt;
}
// binary64 holds all SPU extended single inputs exactly, including exponent
// 255 (a finite normal for SPU) and every representable 24-bit significand.
static double numerical(W w) {
    int exponent=(w>>23)&255;
    if(!exponent) return 0.;
    auto n=std::ldexp(double(0x800000u|(w&0x7fffffu)),exponent-127-23);
    return (w>>31)?-n:n;
}
int main() {
    constexpr W fceq=0x3c2,fcmeq=0x3ca,fcgt=0x2c2,fcmgt=0x2ca;
    constexpr W edge[]={0,0x80000000,1,0x807fffff,0x7fffff,0x800000,0x80800000,
        0x3f7fffff,0x3f800000,0xbf800000,0x40000000,0x7f7fffff,0x7f800000,
        0xff800000,0x7f800001,0x7fc00000,0xffc00000,0x7fffffff,0xffffffff};
    nova::Spu s; unsigned lanes=0;
    auto check=[&](W op,unsigned dst,Quad a,Quad b) {
        s.reg[1]=a;s.reg[2]=b; s.pc=0; put(s,0,rr(op,dst));
        s.step();
        for(unsigned i=0;i<4;++i) {
            double x=numerical(a[i]), y=numerical(b[i]);
            if(op==fcmeq || op==fcmgt) { x=std::abs(x); y=std::abs(y); }
            W expected=(op==fceq || op==fcmeq?x==y:x>y)?UINT32_MAX:0;
            if(s.reg[dst][i]!=expected) {
                std::cerr<<std::hex<<"op="<<op<<" lane="<<i<<" a="<<a[i]<<" b="<<b[i]
                    <<" got="<<s.reg[dst][i]<<" expected="<<expected<<'\n';
                return false;
            }
            ++lanes;
        }
        return true;
    };
    try {
        W state=1234;
        auto next=[&] { state=state*1664525u+1013904223u; return state; };
        for(auto op:{fceq,fcmeq,fcgt,fcmgt}) for(unsigned dst:{1u,2u,3u}) {
            for(auto a:edge) for(auto b:edge)
                if(!check(op,dst,{a,b,a,a^0x80000000u},{b,a,a,b^0x80000000u})) return 1;
            for(unsigned n=0;n<1024;++n) {
                Quad a{},b{};
                for(unsigned i=0;i<4;++i) { a[i]=next(); b[i]=next(); }
                if(!check(op,dst,a,b)) return 2;
            }
        }
        // The preferred result slot drives a real guest branch. This operand
        // pair would be unordered using a host IEEE binary32 comparison.
        s.reg[1]={0x7fc00001,0,0,0};s.reg[2]={0x7fc00000,0,0,0};
        s.pc=0; put(s,0,rr(fcgt,3)); put(s,4,(0x108u<<21)|(2u<<7)|3);
        put(s,8,9);put(s,12,42);
        s.step();s.step();s.step();
        if(!s.stopped || s.stop_code!=42) return 3;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 4; }
    std::cout<<lanes<<" SPU extended-single comparison lanes and guest branch passed\n";
}
