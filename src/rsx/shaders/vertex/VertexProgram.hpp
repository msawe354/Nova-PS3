#pragma once
#include <array>
#include <bitset>
#include <cstdint>

namespace nova::rsx {
struct VertexProgram {
    using Quad=std::array<uint32_t,4>;
    static constexpr unsigned capacity=512;
    std::array<Quad,capacity> code{},constants{};
    std::bitset<capacity> valid;
    Quad pending{};
    unsigned lanes{},load{},start{},constant{};
    bool write(uint32_t method,uint32_t value);
};
}
