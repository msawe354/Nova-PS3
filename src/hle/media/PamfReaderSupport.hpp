#pragma once
#include <cstdint>

namespace nova {
struct Ppu;
uint32_t write_pamf_filter(Ppu& p,uint8_t type,uint8_t channel,uint64_t address);
}
