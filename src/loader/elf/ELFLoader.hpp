#pragma once
#include "lle/HybridModuleManager.hpp"
#include "cpu/ppu/PPU.hpp"
#include "core/Emulator.hpp"
#include <algorithm>
#include <span>

namespace nova {
// Static big-endian PPC64 binaries with a direct entry point.
Ppu load_elf(std::span<const std::uint8_t> image, HybridModuleManager* modules=nullptr);
}
