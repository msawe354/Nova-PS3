#pragma once
#include <array>
#include <bit>
#include <cstdint>
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#include <tmmintrin.h>
#define NOVA_SPU_SSSE3_DISPATCH 1
#endif

namespace nova::spu_shuffle {
using Quad=std::array<uint32_t,4>;
inline Quad portable(const Quad& a,const Quad& b,const Quad& c) {
    Quad out{};
    for(unsigned i=0;i<16;++i) {
        unsigned shift=24-8*(i%4),sel=uint8_t(c[i/4]>>shift),at=sel&15;
        uint32_t byte=sel<128?uint8_t((sel&16?b:a)[at/4]>>(24-8*(at%4))):sel<192?0:sel<224?255:128;
        out[i/4]|=byte<<shift;
    }
    return out;
}
// Operations on the entire quadword, not its four independent word lanes.
enum class Motion : unsigned { rotate_left, shift_right, shift_left };
inline Quad motion_portable(const Quad& a,Motion op,unsigned n) {
    if(op==Motion::rotate_left)n&=15;
    else {
        n=(op==Motion::shift_right?0u-n:n)&31;
        if(n>=16)return {};
    }
    const unsigned words=n/4,bits=8*(n%4);
    auto get=[&](unsigned i){return op==Motion::rotate_left?a[i&3]:i<4?a[i]:0u;};
    Quad out;
    for(unsigned i=0;i<4;i++){
        if(op==Motion::shift_right){
            const unsigned j=i-words;
            out[i]=get(j)>>bits;
            if(bits)out[i]|=get(j-1)<<(32-bits);
        }else{
            const unsigned j=i+words;
            out[i]=get(j)<<bits;
            if(bits)out[i]|=get(j+1)>>(32-bits);
        }
    }
    return out;
}
#ifdef NOVA_SPU_SSSE3_DISPATCH
// For each architectural output byte, choose an architectural source or zero.
// Byte positions in an x86 little-endian word differ by xor 3.
using MotionMask=std::array<uint8_t,16>;
inline constexpr auto motion_masks=[]{
    std::array<std::array<MotionMask,32>,3> t{};
    for(unsigned op=0;op<3;op++)for(unsigned n=0;n<32;n++)for(unsigned i=0;i<16;i++){
        const unsigned j=op==0?(i+n)%16:op==1?i-((0u-n)%32):i+n;
        t[op][n][i^3]=j<16?uint8_t(j^3):uint8_t(0x80);
    }
    return t;
}();
__attribute__((target("ssse3"))) inline Quad motion_native(const Quad& a,Motion op,unsigned n){
    const auto mask=std::bit_cast<__m128i>(motion_masks[static_cast<unsigned>(op)][n&31]);
    return std::bit_cast<Quad>(_mm_shuffle_epi8(std::bit_cast<__m128i>(a),mask));
}
__attribute__((target("ssse3"))) inline Quad native(const Quad& a,const Quad& b,const Quad& c) {
    const auto ctrl=std::bit_cast<__m128i>(c);
    // The SPU indexes bytes in big-endian order inside each 32-bit lane.
    // PSHUFB indexes little-endian host bytes and zeros negative selectors.
    const auto ix=_mm_xor_si128(ctrl,_mm_set1_epi8(3));
    const auto va=_mm_shuffle_epi8(std::bit_cast<__m128i>(a),ix);
    const auto vb=_mm_shuffle_epi8(std::bit_cast<__m128i>(b),ix);
    const auto take_b=_mm_cmpgt_epi8(_mm_setzero_si128(),_mm_slli_epi16(ctrl,3)); // bit 4
    const auto selected=_mm_or_si128(_mm_andnot_si128(take_b,va),_mm_and_si128(take_b,vb));
    const auto top=_mm_and_si128(_mm_srli_epi16(ctrl,4),_mm_set1_epi8(15));
    const auto constants=_mm_setr_epi8(0,0,0,0,0,0,0,0,0,0,0,0,-1,-1,-128,-128);
    return std::bit_cast<Quad>(_mm_or_si128(selected,_mm_shuffle_epi8(constants,top)));
}
#endif
inline Quad motion(const Quad& a,Motion op,unsigned n) {
#ifdef NOVA_SPU_SSSE3_DISPATCH
    if(__builtin_cpu_supports("ssse3"))return motion_native(a,op,n);
#endif
    return motion_portable(a,op,n);
}
inline Quad execute(const Quad& a,const Quad& b,const Quad& c) {
#ifdef NOVA_SPU_SSSE3_DISPATCH
    if(__builtin_cpu_supports("ssse3")) return native(a,b,c);
#endif
    return portable(a,b,c);
}
}
#undef NOVA_SPU_SSSE3_DISPATCH
