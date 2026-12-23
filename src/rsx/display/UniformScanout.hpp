#pragma once
#include <cstdint>
#include <cstring>
#include <span>

namespace nova::rsx {
// FIFO trace checks all four channels. Adjacent RGBA words must be equal
// throughout, including across block boundaries. Both ranges are read-only.
inline bool uniform_scanout(std::span<const std::uint8_t> pixels) {
    if(pixels.size()%4) return false;
    if(pixels.size()<=4) return true;
    if(std::memcmp(pixels.data(),pixels.data()+4,4)) return false;
    std::size_t i=8;
    for(;pixels.size()-i>=64;i+=64)
        if(std::memcmp(pixels.data()+i-4,pixels.data()+i,64)) return false;
    return i==pixels.size() || !std::memcmp(pixels.data()+i-4,pixels.data()+i,pixels.size()-i);
}
}
