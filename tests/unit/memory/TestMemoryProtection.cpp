#include "cpu/ppu/PPU.hpp"
#include "core/Emulator.hpp"
#include <string_view>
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
    try { nova::execute(cpu,1); return 9; }
    catch(const std::out_of_range& error) {
        std::string_view message=error.what();
        if(!message.contains("PPU thread=1 pc=0") ||
           !message.contains("opcode=62 write ea=4092")) return 10;
    }
    cpu.pc=4096;
    try { nova::execute(cpu,1); return 11; }
    catch(const std::out_of_range& error) {
        if(!std::string_view(error.what()).contains("pc=4096 fetch")) return 12;
    }
    cpu.pc=0;
    cpu.pages.clear();
    cpu.pages.map(0,8,1);
    if(cpu.fetch(0)!=0xf8640000) return 6;
    try { cpu.load(0); return 7; } catch(const std::out_of_range&) {}
    if(cpu.pages.allows(~0ULL,8,nova::MemoryManager::Read)) return 8;
}
