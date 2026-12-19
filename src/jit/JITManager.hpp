#pragma once
#include "cpu/ppu/PPU.hpp"
#include <memory>

namespace nova {
class JITManager {
    struct Cache;
    std::unique_ptr<Cache> cache;
public:
    JITManager();
    ~JITManager();
    // Returns the exact number of guest instructions executed, or zero for fallback.
    unsigned run(Ppu& cpu,unsigned remaining);
    unsigned compiled() const;
};
}
