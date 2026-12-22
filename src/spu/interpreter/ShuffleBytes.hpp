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
#ifdef NOVA_SPU_SSSE3_DISPATCH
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
inline Quad execute(const Quad& a,const Quad& b,const Quad& c) {
#ifdef NOVA_SPU_SSSE3_DISPATCH
    if(__builtin_cpu_supports("ssse3")) return native(a,b,c);
#endif
    return portable(a,b,c);
}
}
#undef NOVA_SPU_SSSE3_DISPATCH
