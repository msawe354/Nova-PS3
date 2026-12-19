#pragma once
#include "cpu/ppu/PPU.hpp"
#include <optional>
#include <string>

namespace nova {
struct Lv2 {
    std::uint32_t pid=1;
    std::optional<unsigned> dispatch(Ppu& cpu) const;
};
}
