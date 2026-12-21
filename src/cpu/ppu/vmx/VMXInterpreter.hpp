#pragma once
#include <array>
#include <cmath>
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <string>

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
    } else if(xo==1036 || xo==1100) {
        const int shift=(y[15]>>3)&15;
        for(int i=0;i<16;i++) {
            const int j=xo==1036?i+shift:i-shift;
            if(j>=0 && j<16) out[i]=x[j];
        }
    } else if((xo&1023)==198 || (xo&1023)==454 || (xo&1023)==710) {
        bool all=true,any=false;
        for(unsigned i=0;i<16;i+=4) {
            auto u=std::bit_cast<float>(lane(x,i,4)),v=std::bit_cast<float>(lane(y,i,4));
            bool match=(xo&1023)==198?u==v:(xo&1023)==454?u>=v:u>v;
            put(out,i,4,match?UINT32_MAX:0);
            all&=match;any|=match;
        }
        if(xo&1024) cr=(cr&~0xf0u)|(all?0x80u:any?0:0x20u);
    } else if(xo==266 || xo==330 || xo==778 || xo==842 ||
              xo==1034 || xo==1098 || xo==650 || xo==714 || xo==586) {
        for(unsigned i=0;i<16;i+=4) {
            auto raw=lane(y,i,4);
            float value=std::bit_cast<float>(raw);
            switch(xo) {
            case 266: value=1.0f/value;break;
            case 330: value=1.0f/std::sqrt(value);break;
            case 778: value=std::ldexp(float(raw),-int(a));break;
            case 842: value=std::ldexp(float(std::bit_cast<int32_t>(raw)),-int(a));break;
            case 586: value=std::trunc(value);break;
            case 650: value=std::ceil(value);break;
            case 714: value=std::floor(value);break;
            default: {
                float other=std::bit_cast<float>(lane(x,i,4));
                if(std::isnan(other)) value=other;
                else if(!std::isnan(value)) {
                    if(value==0 && other==0)
                        value=std::bit_cast<float>(xo==1034?raw&lane(x,i,4):raw|lane(x,i,4));
                    else value=xo==1034?std::fmax(value,other):std::fmin(value,other);
                }
            }
            }
            put(out,i,4,std::bit_cast<uint32_t>(value));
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
        if(width>4) throw std::runtime_error("unsupported VMX XO "+std::to_string(xo));
        bool all=true,any=false;
        for(unsigned i=0;i<16;i+=width) {
            uint32_t value;
            switch(xo&~192u) {
            case 0: value=lane(x,i,width)+lane(y,i,width); break;
            case 1024: value=lane(x,i,width)-lane(y,i,width); break;
            case 4: case 260: case 516: case 772: {
                unsigned bits=width*8,n=lane(y,i,width)&(bits-1);
                auto u=lane(x,i,width);
                if((xo&~192u)==4) value=n?(u<<n)|(u>>(bits-n)):u;
                else if((xo&~192u)==260) value=u<<n;
                else if((xo&~192u)==516) value=u>>n;
                else value=std::bit_cast<int32_t>(u<<(32-bits))>>(32-bits+n);
                break;
            }
            case 2: case 258: case 514: case 770: {
                auto u=lane(x,i,width),v=lane(y,i,width);
                auto sign=(xo&256)?1u<<(width*8-1):0u;
                value=((u^sign)<(v^sign))==bool(xo&512)?u:v;
                break;
            }
            case 6: case 1030: case 518: case 1542: case 774: case 1798: {
                auto sign=(xo&256)?1u<<(width*8-1):0u;
                auto u=lane(x,i,width)^sign,v=lane(y,i,width)^sign;
                bool match=(xo&512)?u>v:u==v;
                all&=match; any|=match;
                value=match?UINT32_MAX:0;
                break;
            }
            case 12: case 268:
                value=lane((i/width)&1?y:x,(xo&256?8:0)+(i/(2*width))*width,width);
                break;
            case 524: value=lane(y,(a*width)&15,width); break;
            case 780: value=a&16?a-32:a; break;
            default: throw std::runtime_error("unsupported VMX XO "+std::to_string(xo));
            }
            put(out,i,width,value);
        }
        if((xo&1024) && (xo&63)==6) cr=(cr&~0xf0u)|(all?0x80u:any?0:0x20u);
    }
    regs[t]=out;
}
}
