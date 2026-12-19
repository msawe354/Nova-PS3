#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nova {
struct Ppu {
    using Word = std::uint32_t;
    using Address = std::uint64_t;
    std::array<Address, 32> gpr{};
    Address pc{}, lr{}, ctr{};
    Word cr{};
    bool summary_overflow{};
    std::vector<std::uint8_t> memory;

    explicit Ppu(std::size_t bytes) : memory(bytes) {}

    void check(Address a) const {
        if (a > memory.size() || memory.size() - a < 4)
            throw std::out_of_range("unmapped word");
    }

    Word load(Address a) const {
        check(a);
        Word w = 0;
        for (unsigned i = 0; i < 4; ++i)
            w = (w << 8) | memory[a + i];
        return w;
    }

    void store(Address a, Word w) {
        check(a);
        for (unsigned i = 0; i < 4; ++i)
            memory[a + i] = static_cast<std::uint8_t>(w >> (24 - 8*i));
    }

    void step();
};
}
