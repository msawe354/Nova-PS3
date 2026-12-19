#pragma once
#include "cpu/ppu/PPU.hpp"
#include <optional>
#include <string>

namespace nova {
struct Lv2 {
    std::uint32_t pid=1;
    static uint32_t memory_call(Ppu& cpu);
    std::optional<unsigned> dispatch(Ppu& cpu) const;
};
}
