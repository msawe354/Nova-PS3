#pragma once
#include "ppu.hpp"
#include <optional>
#include <string>

namespace nova {
struct Lv2 {
    std::uint32_t pid=1;
    std::optional<unsigned> dispatch(Ppu& cpu) const {
        auto& r=cpu.gpr;
        switch(r[11]) {
        case 1: r[3]=pid; return {}; // process_getpid
        case 3: return unsigned(r[3]); // process_exit
        case 41: return unsigned(r[3]); // ppu_thread_exit, sole thread
        default: break;
        }
        throw std::runtime_error("unsupported LV2 syscall "+std::to_string(r[11]));
    }
};
}
