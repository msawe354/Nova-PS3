#pragma once
#include <array>
#include <cmath>
#include <bit>
#include <cstdint>
#include <stdexcept>

namespace nova::vmx {
using Vector=std::array<uint8_t,16>;
using Registers=std::array<Vector,32>;
inline uint32_t lane(const Vector& v,unsigned i,unsigned width) {
    uint32_t result=0;
    for(unsigned j=0;j<width;j++) result=(result<<8)|v[i+j];
    return result;
}
inline void put(Vector& v,unsigned i,unsigned width,uint32_t x) {
    for(unsigned j=0;j<width;j++) v[i+width-1-j]=uint8_t(x>>(8*j));
}
inline void execute(Registers& regs,uint32_t op,uint32_t& cr) {
    auto t=(op>>21)&31,a=(op>>16)&31,b=(op>>11)&31,c=(op>>6)&31;
    const auto &x=regs[a],&y=regs[b],&z=regs[c];
    auto xo=op&2047;
    Vector out{};
    if((xo&63)==43 || (xo&63)==44 || (xo&63)==42) {
        for(unsigned i=0;i<16;i++) {
            if((xo&63)==42) out[i]=(x[i]&~z[i])|(y[i]&z[i]);
            else {
                auto j=(xo&63)==43?z[i]&31:i+(c&15);
                out[i]=j<16?x[j]:y[j-16];
            }
        }
    } else if(xo==10 || xo==74 || (xo&63)==46 || (xo&63)==47) {
        for(unsigned i=0;i<16;i+=4) {
            auto get=[&](const Vector& v){return std::bit_cast<float>(lane(v,i,4));};
            float v=xo==10?get(x)+get(y):xo==74?get(x)-get(y):
                (xo&63)==46?std::fma(get(x),get(z),get(y)):std::fma(-get(x),get(z),get(y));
            put(out,i,4,std::bit_cast<uint32_t>(v));
        }
    } else if(xo==1028 || xo==1092 || xo==1156 || xo==1220 || xo==1284) {
        for(unsigned i=0;i<16;i++) {
            switch(xo) {
            case 1028: out[i]=x[i]&y[i]; break;
            case 1092: out[i]=x[i]&~y[i]; break;
            case 1156: out[i]=x[i]|y[i]; break;
            case 1220: out[i]=x[i]^y[i]; break;
            case 1284: out[i]=~(x[i]|y[i]); break;
            }
        }
    } else {
        auto width=1u<<((xo>>6)&3);
        if(width>4) throw std::runtime_error("unsupported VMX element width");
        bool all=true,any=false;
        for(unsigned i=0;i<16;i+=width) {
            uint32_t value;
            switch(xo&~192u) {
            case 0: value=lane(x,i,width)+lane(y,i,width); break;
            case 1024: value=lane(x,i,width)-lane(y,i,width); break;
            case 6: case 1030: {
                bool same=lane(x,i,width)==lane(y,i,width);
                all&=same; any|=same;
                value=same?UINT32_MAX:0;
                break;
            }
            case 12: case 268:
                value=lane((i/width)&1?y:x,(xo&256?8:0)+(i/(2*width))*width,width);
                break;
            case 524: value=lane(y,(a*width)&15,width); break;
            case 780: value=a&16?a-32:a; break;
            default: throw std::runtime_error("unsupported VMX instruction");
            }
            put(out,i,width,value);
        }
        if((xo&~192u)==1030) cr=(cr&~0xf0u)|(all?0x80u:any?0:0x20u);
    }
    regs[t]=out;
}
}
