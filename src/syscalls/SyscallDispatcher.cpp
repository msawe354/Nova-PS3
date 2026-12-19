#include "kernel/LV2Kernel.hpp"

namespace nova {
std::optional<unsigned> Lv2::dispatch(Ppu& cpu) const {
        auto& r=cpu.gpr;
        switch(r[11]) {
        case 1: r[3]=pid; return {}; // process_getpid
        case 3: return unsigned(r[3]); // process_exit
        case 41: return unsigned(r[3]); // ppu_thread_exit, sole thread
        default: break;
        }
        throw std::runtime_error("unsupported LV2 syscall "+std::to_string(r[11]));
    }

}
