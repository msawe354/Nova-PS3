#pragma once
#include "loader/self/SELFHeader.hpp"
namespace nova {
std::vector<uint8_t> decode_app(const Self& self,std::span<const uint8_t> profile);
}
