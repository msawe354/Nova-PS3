#include "kernel/LV2Kernel.hpp"

namespace nova {
std::optional<unsigned> Lv2::dispatch(Ppu& cpu) const {
        auto& r=cpu.gpr;
        switch(r[11]) {
        case 147: r[3]=79800000; return {};
        case 1: r[3]=pid; return {}; // process_getpid
        case 3: return unsigned(r[3]); // process_exit
        case 41: return unsigned(r[3]); // ppu_thread_exit, sole thread
        case 348: case 349:
            r[3]=memory_call(cpu);
            return {};
        case 352: {
            auto out=r[3];
            cpu.pages.require(out,8,MemoryManager::Write);
            cpu.store(out,cpu.memory.size());
            cpu.store(out+4,cpu.pages.available());
            r[3]=0;
            return {};
        }
        default: break;
        }
        throw std::runtime_error("unsupported LV2 syscall "+std::to_string(r[11]));
    }

}
