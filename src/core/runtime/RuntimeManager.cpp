#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
namespace nova {
unsigned execute(Ppu& cpu,unsigned budget) {
    const Lv2 kernel;
    for(unsigned i=0;i<budget;i++) {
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
