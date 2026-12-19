#include "cpu/ppu/PPU.hpp"
int main(){
    nova::Ppu cpu(8192);
    cpu.store(4092,0x11223344);
    cpu.pages.protect(4096,4096,4);
    try { cpu.store(4094,0); return 1; } catch(const std::out_of_range&) {}
    if(cpu.load(4092)!=0x11223344) return 2;
    try { cpu.fetch(4096); return 3; } catch(const std::out_of_range&) {}
    cpu.store(0,0xf8640000); // std r3,0(r4)
    cpu.gpr[4]=4092;
    try { cpu.step(); return 4; } catch(const std::out_of_range&) {}
    if(cpu.load(4092)!=0x11223344 || cpu.pc) return 5;
    cpu.pages.clear();
    cpu.pages.map(0,8,1);
    if(cpu.fetch(0)!=0xf8640000) return 6;
    try { cpu.load(0); return 7; } catch(const std::out_of_range&) {}
    if(cpu.pages.allows(~0ULL,8,nova::MemoryManager::Read)) return 8;
}
