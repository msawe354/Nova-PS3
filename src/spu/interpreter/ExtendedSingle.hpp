#pragma once
#include <bit>
#include <cstdint>

namespace nova::spu_single {
// IBM SPU ISA 9.1: exponent zero denotes zero regardless of sign and
// fraction; exponent 255 denotes a finite extended-range normal.
inline uint32_t order_key(uint32_t raw,bool magnitude_only) {
    const uint32_t mag=raw&0x7fffffffu;
    if(mag<0x00800000u) return 0x80000000u;
    return !magnitude_only && (raw>>31)?~raw:mag|0x80000000u;
}
// Exact integer scaling / truncation on the encoded 24-bit significand.
// Called only for architectural scales 0..127.
inline uint32_t to_fixed(uint32_t raw,unsigned scale,bool uns) {
    const unsigned e=(raw>>23)&255;
    const bool negative=raw>>31;
    if(!e || (uns && negative)) return 0;
    const int power=int(e)-127+int(scale);
    if(power<0) return 0;
    if(power>=(uns?32:31)) return uns?UINT32_MAX:negative?0x80000000u:0x7fffffffu;
    const uint32_t sig=0x800000u|(raw&0x7fffffu);
    const uint32_t mag=power>=23?sig<<(power-23):sig>>(23-power);
    return negative?0u-mag:mag;
}
// Normalize a signed/unsigned integer magnitude and truncate to 24 bits.
// A legal scale cannot overflow the extended exponent range; the only
// nonzero results below Smin occur for unit magnitude divided by 2^127.
inline uint32_t from_fixed(uint32_t raw,unsigned scale,bool uns,uint32_t& flags) {
    const bool negative=!uns && (raw>>31);
    const uint32_t magnitude=negative?0u-raw:raw;
    if(!magnitude) return 0;
    const unsigned leading=31u-std::countl_zero(magnitude);
    const int exponent=int(leading)+127-int(scale);
    if(exponent<=0) {flags|=3;return 0;} // sticky UNF | DIFF; always positive zero
    const uint32_t sig=leading>=23?magnitude>>(leading-23):magnitude<<(23-leading);
    return (negative?0x80000000u:0)|(uint32_t(exponent)<<23)|(sig&0x7fffffu);
}
}
