#pragma once
#include "cpu/ppu/PPU.hpp"
#include <span>

namespace nova {
// Returns per-record counts for the plain, not-yet-finalized PSL1GHT import
// layout. Does not patch ELF bytes, guest memory, instructions or functions.
std::map<uint32_t,unsigned> psl1ght_import_counts(std::span<const uint8_t> image,
                                                 const Ppu& cpu,uint32_t param);
}
