#pragma once
#include "cpu/ppu/PPU.hpp"
#include <string_view>
namespace nova {
using HostCall=void(*)(Ppu&);
HostCall resolve_hle(std::string_view module,uint32_t nid);
}
