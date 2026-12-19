#pragma once
#include "cpu/ppu/PPU.hpp"
#include "spu/RawSPU.hpp"
#include <optional>
#include <string>

namespace nova {
struct Lv2 {
    std::uint32_t pid=1;
    uint32_t main_priority=1001;
    static uint32_t memory_call(Ppu& cpu);
    unsigned spu_count{},raw_limit{};
    std::array<std::shared_ptr<RawSpu>,5> raw;
    uint32_t spu_call(Ppu& cpu);
    uint32_t mapper_call(Ppu& cpu);
    std::optional<unsigned> dispatch(Ppu& cpu);
};
}
