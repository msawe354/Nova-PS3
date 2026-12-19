#pragma once
#include "lle/HybridModuleManager.hpp"
#include "cpu/ppu/PPU.hpp"
namespace nova {
unsigned execute(Ppu& cpu,unsigned budget, const HybridModuleManager* modules=nullptr);
}
