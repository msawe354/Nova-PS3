#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
namespace nova {
unsigned execute(Ppu& cpu,unsigned budget, const HybridModuleManager* modules) {
    const Lv2 kernel;
    JITManager jit;
    while(budget) {
        if(modules && !modules->empty()) {
            if(modules->invoke(cpu)) { --budget; continue; }
        } else if(auto n=jit.run(cpu,budget)) { budget-=n; continue; }
        --budget;
        if(cpu.fetch(cpu.pc)==0x44000002) {
            auto status=kernel.dispatch(cpu);
            cpu.pc+=4;
            if(status) return *status;
            continue;
        }
        cpu.step();
    }
    throw std::runtime_error("PPU instruction limit");
}
}
