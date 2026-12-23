#pragma once
#include <algorithm>
#include <cstdint>
namespace nova {
struct Ppu;
struct ThreadState;
// A false return means only that guest RAM is exhausted; malformed templates still throw.
bool try_setup_static_tls(Ppu& memory,ThreadState& thread);
inline constexpr uint64_t ppu_tp_bias=0x7000;
constexpr uint64_t tls_block_offset(uint64_t align) {return std::max<uint64_t>(0x100,align);}
// Set up storage/r13 without clobbering CRT arguments or fabricating a call.
void setup_static_tls(Ppu&);
}
