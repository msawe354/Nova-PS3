#pragma once
#include <cstdint>

namespace nova {
struct Ppu;
void advance_audio(Ppu&,uint64_t now);
uint64_t next_audio_block(const Ppu&);
}
