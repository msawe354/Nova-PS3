#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
#include <cstdio>
#include <cstdlib>
namespace nova {
unsigned execute(Ppu& cpu,unsigned budget, const HybridModuleManager* modules) {
    Lv2 kernel;
    JITManager jit;
    const bool trace=std::getenv("NOVA_TRACE")!=nullptr;
    while(budget) {
        for(unsigned i=0;i<kernel.raw_limit;++i)
            if(kernel.raw[i]) kernel.raw[i]->tick();
        if(trace && budget>999820) std::fprintf(stderr,"%x %08x %x %x %x %x %x %x\n",
            unsigned(cpu.pc),cpu.fetch(cpu.pc),unsigned(cpu.gpr[1]),unsigned(cpu.gpr[2]),
            unsigned(cpu.gpr[3]),unsigned(cpu.gpr[4]),unsigned(cpu.gpr[9]),unsigned(cpu.gpr[31]));
        if(modules && !modules->empty()) {
            if(modules->invoke(cpu)) { --budget; continue; }
        } else if(!kernel.raw_limit) {
            if(auto n=jit.run(cpu,budget)) { budget-=n; continue; }
        }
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
