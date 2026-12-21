#pragma once
#include <cstdint>
#include <optional>
namespace nova {
struct Ppu;
struct SysutilCallbackEntry {uint32_t entry,toc;};
std::optional<SysutilCallbackEntry> sysutil_descriptor(const Ppu&,uint64_t pointer);
inline constexpr uint32_t sysutil_return_pc=0xffffffe8;
void resume_sysutil(Ppu&);
}
