#pragma once
#include "lle/HybridModuleManager.hpp"
#include "cpu/ppu/PPU.hpp"
namespace nova {
struct RuntimeStats {uint64_t compiled_steps{}; unsigned display_polls{};};
unsigned execute(Ppu& cpu,unsigned budget,const HybridModuleManager* modules=nullptr,RuntimeStats* stats=nullptr);
}
