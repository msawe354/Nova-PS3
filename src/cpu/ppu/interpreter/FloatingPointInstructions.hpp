#pragma once
#include "cpu/ppu/PPU.hpp"
#include <cmath>

namespace nova {
inline void floating_point(Ppu& p,uint32_t op) {
    auto t=(op>>21)&31,a=(op>>16)&31,b=(op>>11)&31,c=(op>>6)&31;
    auto xo=(op>>1)&1023;
    bool single=op>>26==59;
    auto& f=p.fpr;
    struct Record {
        Ppu& cpu;
        bool enabled;
        ~Record() {
            if(enabled) cpu.cr=(cpu.cr&~0x0f000000u)|((cpu.fpscr>>4)&0x0f000000u);
        }
    } record{p,bool(op&1)};
    auto write_status=[&](uint32_t mask,uint32_t bits) {
        auto& status=p.fpscr;
        status=(status&~mask)|(bits&mask);
        // VX and FEX summarize the individual exception and enable flags.
        status&=~0x60000000u;
        if(status&0x01f80700u) status|=0x20000000u;
        if((status>>22)&status&0xf8u) status|=0x40000000u;
    };
    auto raise=[&](uint32_t flags) {
        if(flags&~p.fpscr) flags|=0x80000000u;
        write_status(flags,flags);
    };
    if(!single) {
        switch(xo) {
        case 583: f[t]=std::bit_cast<double>(uint64_t(p.fpscr)); return;
        case 711: {
            uint32_t mask=0;
            for(unsigned i=0;i<8;i++) if(op&(1u<<(17+i))) mask|=15u<<(4*i);
            write_status(mask,uint32_t(std::bit_cast<uint64_t>(f[b])));
            return;
        }
        case 134: {
            unsigned shift=28-(t&28);
            write_status(15u<<shift,((op>>12)&15)<<shift);
            return;
        }
        case 38: case 70:
            write_status(0x80000000u>>t,xo==38?UINT32_MAX:0);
            return;
        case 64: {
            unsigned src=28-(a&28),dest=28-(t&28);
            p.cr=(p.cr&~(15u<<dest))|(((p.fpscr>>src)&15)<<dest);
            write_status((15u<<src)&0x9ff80700u,0);
            return;
        }
        case 0: case 32: {
            uint32_t flags=std::isunordered(f[a],f[b])?1:f[a]<f[b]?8:f[a]>f[b]?4:2;
            p.fpscr=(p.fpscr&~0xf000u)|(flags<<12);
            auto shift=28-(t&28);
            p.cr=(p.cr&~(15u<<shift))|(flags<<shift);
            return;
        }
        case 12: f[t]=float(f[b]); return;
        case 40: f[t]=-f[b]; return;
        case 72: f[t]=f[b]; return;
        case 136: f[t]=-std::abs(f[b]); return;
        case 264: f[t]=std::abs(f[b]); return;
        case 846: f[t]=double(std::bit_cast<int64_t>(f[b])); return;
        case 14: case 15: case 814: case 815: {
            double x=f[b];
            switch((xo&1)?1u:p.fpscr&3u) {
            case 0: {
                double whole=std::trunc(x),fraction=std::abs(x-whole);
                if(fraction>0.5 || (fraction==0.5 && std::fmod(whole,2)!=0))
                    whole+=std::copysign(1.,x);
                x=whole;
                break;
            }
            case 1: x=std::trunc(x);break;
            case 2: x=std::ceil(x);break;
            case 3: x=std::floor(x);break;
            }
            bool invalid=!std::isfinite(x) || (xo<16?x<INT32_MIN || x>INT32_MAX:x< -0x1p63 || x>=0x1p63);
            p.fpscr&=~0x60000u;
            if(invalid) raise(0x100u);
            else if(x!=f[b]) {
                p.fpscr|=std::abs(x)>std::abs(f[b])?0x60000u:0x20000u;
                raise(0x02000000u);
            }
            if(xo<16) {
                int32_t v=std::isnan(x)||x<=INT32_MIN?INT32_MIN:x>=INT32_MAX?INT32_MAX:int32_t(x);
                f[t]=std::bit_cast<double>(uint64_t(0xfff8000000000000ull|uint32_t(v)));
            } else {
                int64_t v=std::isnan(x)||x<=-0x1p63?INT64_MIN:x>=0x1p63?INT64_MAX:int64_t(x);
                f[t]=std::bit_cast<double>(v);
            }
            return;
        }
        }
    }
    double x;
    switch(xo&31) {
    case 18: x=f[a]/f[b]; break;
    case 20: x=f[a]-f[b]; break;
    case 21: x=f[a]+f[b]; break;
    case 22: x=std::sqrt(f[b]); break;
    case 23: x=f[a]>=0?f[c]:f[b]; break;
    case 24: x=1.0/f[b]; break;
    case 26: x=1.0/std::sqrt(f[b]); break;
    case 25: x=f[a]*f[c]; break;
    case 28: case 29: case 30: case 31:
        x=std::fma(f[a],f[c],xo&1?f[b]:-f[b]);
        if(xo&2) x=-x;
        break;
    default: throw std::runtime_error("unsupported floating point opcode");
    }
    auto kind=xo&31;
    if(kind==18 && f[a]==0 && f[b]==0) raise(0x00200000u);
    else if(kind==18 && std::isinf(f[a]) && std::isinf(f[b])) raise(0x00400000u);
    else if((kind==24 || kind==26 || (kind==18 && std::isfinite(f[a]))) && f[b]==0)
        raise(0x04000000u);
    else if((kind==22 || kind==26) && f[b]<0) raise(0x200u);
    else if((kind==20 || kind==21) && std::isnan(x) && std::isinf(f[a]) && std::isinf(f[b]))
        raise(0x00800000u);
    else if((kind==25 || kind>=28) && ((f[a]==0 && std::isinf(f[c])) || (f[c]==0 && std::isinf(f[a]))))
        raise(0x00100000u);
    f[t]=single?double(float(x)):x;
    uint32_t cls=std::isnan(f[t])?17:f[t]==0?(std::signbit(f[t])?18:2):f[t]<0?8:4;
    if(std::isinf(f[t])) cls|=1;
    if(std::fpclassify(f[t])==FP_SUBNORMAL) cls|=16;
    p.fpscr=(p.fpscr&~0x1f000u)|(cls<<12);
}
}
