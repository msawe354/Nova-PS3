#pragma once
#include "hle/HLEModule.hpp"
namespace nova {
inline constexpr uint32_t vdec_callback_return=0xffffffe4;
HostCall vdec_function(uint32_t nid);
void resume_vdec_callback(Ppu&);
}
