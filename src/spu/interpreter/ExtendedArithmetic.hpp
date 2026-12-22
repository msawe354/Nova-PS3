#pragma once
#include <bit>
#include <cstdint>
#include <utility>

namespace nova::spu_single {
inline uint32_t operand_magnitude(uint32_t raw,uint32_t& flags) {
    const uint32_t mag=raw&0x7fffffffu,exp=mag>>23;
    if(exp==255 || (!exp && mag)) flags|=1; // IEEE-noncompliant operand
    return exp?mag:0;
}
// Encode an exact integer magnitude multiplied by 2^weight. Overflow is
// tested before truncation: Smax plus even one discarded bit overflows.
inline uint32_t pack_exact(uint32_t sign,uint64_t mag,int weight,uint32_t& flags,bool extra_tail=false) {
    if(!mag) return 0;
    int high=63-std::countl_zero(mag),exp=high+weight+127;
    if(exp<=0) {flags|=3;return 0;}
    unsigned drop=high>23?unsigned(high-23):0;
    auto sig=high>=23?mag>>drop:mag<<(23-high);
    if(exp>255 || (exp==255 && sig==0xffffff && (extra_tail || (mag&((1ull<<drop)-1))))) {
        flags|=5;return sign|0x7fffffffu;
    }
    if(exp==255)flags|=1;
    return sign|(uint32_t(exp)<<23)|(uint32_t(sig)&0x7fffffu);
}
inline uint32_t multiply(uint32_t a,uint32_t b,uint32_t& flags) {
    auto x=operand_magnitude(a,flags),y=operand_magnitude(b,flags);
    if(!x || !y) return 0;
    auto sx=0x800000u|(x&0x7fffffu),sy=0x800000u|(y&0x7fffffu);
    return pack_exact((a^b)&0x80000000u,uint64_t(sx)*sy,int(x>>23)+int(y>>23)-300,flags);
}
inline uint32_t add_sub(uint32_t a,uint32_t b,bool subtract,uint32_t& flags) {
    if(subtract)b^=0x80000000u;
    auto x=operand_magnitude(a,flags),y=operand_magnitude(b,flags);
    if(x<y){std::swap(x,y);std::swap(a,b);}
    const uint32_t sign=a&0x80000000u;
    if(!y) return x?sign|x:0;
    const bool same=!((a^b)>>31);
    unsigned gap=(x>>23)-(y>>23);
    if(gap>32) {
        // y lies strictly below one ULP even at x's previous exponent.
        // Subtracting any nonzero y then truncating gives x's predecessor.
        if(same && x==0x7fffffffu) flags|=5;
        return sign|(same?x:x-1);
    }
    uint64_t hi=uint64_t(0x800000u|(x&0x7fffffu))<<gap;
    uint32_t lo=0x800000u|(y&0x7fffffu);
    return pack_exact(sign,same?hi+lo:hi-lo,int(y>>23)-150,flags);
}
inline uint32_t fused(uint32_t a,uint32_t b,uint32_t c,unsigned op,uint32_t& flags) {
    // The 48-bit significand product is not rounded or range-limited here.
    const auto x=operand_magnitude(a,flags),y=operand_magnitude(b,flags),z=operand_magnitude(c,flags);
    uint32_t sp=((a^b)&0x80000000u)^(op==13?0x80000000u:0);
    uint32_t sc=(c&0x80000000u)^(op==15?0x80000000u:0);
    if(!x || !y) return z?sc|z:0;
    uint64_t product=uint64_t(0x800000u|(x&0x7fffffu))*(0x800000u|(y&0x7fffffu));
    int wp=int(x>>23)+int(y>>23)-300;
    if(!z) return pack_exact(sp,product,wp,flags);
    uint64_t addend=0x800000u|(z&0x7fffffu);
    int wc=int(z>>23)-150;
    // Normalize each exact term to bit 62, leaving a spare bit for addition.
    // A shifted-out fraction requires an exponent gap of at least 16 (the
    // wider term has only 48 bits), hence cannot affect cancellation within
    // the retained 24-bit precision except by borrowing one alignment unit.
    auto normalize=[](uint64_t& v,int& w) {
        const int high=63-std::countl_zero(v);w+=high;v<<=62-high;
    };
    normalize(product,wp);normalize(addend,wc);
    if(wp<wc || (wp==wc && product<addend)){
        std::swap(product,addend);std::swap(wp,wc);std::swap(sp,sc);
    }
    const unsigned gap=unsigned(wp-wc);
    const bool tail=gap>=64 || (addend&((1ull<<gap)-1));
    const uint64_t lo=gap<64?addend>>gap:0;
    const uint64_t magnitude=sp==sc?product+lo:product-lo-uint64_t(tail);
    return pack_exact(sp,magnitude,wp-62,flags,tail);
}
}
