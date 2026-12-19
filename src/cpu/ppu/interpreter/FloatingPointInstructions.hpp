#pragma once
#include "cpu/ppu/PPU.hpp"
#include <cmath>

namespace nova {
inline void floating_point(Ppu& p,uint32_t op) {
    auto t=(op>>21)&31,a=(op>>16)&31,b=(op>>11)&31,c=(op>>6)&31;
    auto xo=(op>>1)&1023;
    bool single=op>>26==59;
    auto& f=p.fpr;
    if(op&1) throw std::runtime_error("unsupported floating point record form");
    if(!single) {
        switch(xo) {
        case 0: case 32: {
            uint32_t flags=std::isunordered(f[a],f[b])?1:f[a]<f[b]?8:f[a]>f[b]?4:2;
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
            auto x=xo&1?std::trunc(f[b]):std::nearbyint(f[b]);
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
    case 25: x=f[a]*f[c]; break;
    case 28: case 29: case 30: case 31:
        x=std::fma(f[a],f[c],xo&1?f[b]:-f[b]);
        if(xo&2) x=-x;
        break;
    default: throw std::runtime_error("unsupported floating point opcode");
    }
    f[t]=single?double(float(x)):x;
}
}
