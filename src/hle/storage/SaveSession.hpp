#pragma once
#include <cstdint>
namespace nova {
struct Ppu;
inline constexpr uint32_t save_return_pc=0xfffffff4;
void resume_save(Ppu&);
}
