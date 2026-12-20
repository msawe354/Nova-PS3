#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <cstdio>
#include <cstdlib>
namespace nova {
unsigned execute(Ppu& cpu,unsigned budget, const HybridModuleManager* modules) {
    Lv2 kernel;
    JITManager jit;
    const bool trace=std::getenv("NOVA_TRACE")!=nullptr;
    const auto start_budget=budget;
    std::optional<unsigned> exiting;
    constexpr uint64_t return_to_exit=0xfffffffc;
    while(budget) {
        if(!exiting) {
            if(cpu.pc==ThreadState::return_pc && !cpu.ended) cpu.threads.finish(cpu);
            if(cpu.ended && cpu.threads.other.empty()) return unsigned(cpu.exit_code);
            if(cpu.threads.reschedule || (!cpu.threads.other.empty() && ++cpu.threads.slice>=256))
                cpu.threads.schedule(cpu,&budget);
        }
        if(cpu.sysutil.scheduler) cpu.sysutil.scheduler->tick(&cpu);
        if(exiting && cpu.pc==return_to_exit) {
            if(cpu.exit_handlers.empty()) return *exiting;
            auto descriptor=cpu.exit_handlers.back();
            cpu.exit_handlers.pop_back();
            cpu.pc=cpu.load(descriptor);
            cpu.gpr[2]=cpu.load(descriptor+4);
            cpu.lr=return_to_exit;
        }
        for(unsigned i=0;i<kernel.raw_limit;++i)
            if(kernel.raw[i]) kernel.raw[i]->tick(&cpu);
        if(trace && start_budget-budget<180) std::fprintf(stderr,"%x %08x %x %x %x %x %x %x\n",
            unsigned(cpu.pc),cpu.fetch(cpu.pc),unsigned(cpu.gpr[1]),unsigned(cpu.gpr[2]),
            unsigned(cpu.gpr[3]),unsigned(cpu.gpr[4]),unsigned(cpu.gpr[9]),unsigned(cpu.gpr[31]));
        if(modules && !modules->empty()) {
            if(modules->invoke(cpu)) { --budget; continue; }
        } else if(!kernel.raw_limit && cpu.threads.other.empty()) {
            if(auto n=jit.run(cpu,budget)) { budget-=n; continue; }
        }
        --budget;
        if(cpu.fetch(cpu.pc)==0x44000002) {
            auto status=kernel.dispatch(cpu);
            cpu.pc+=4;
            if(status) {
                if(cpu.gpr[11]!=3 || cpu.exit_handlers.empty()) return *status;
                exiting=status;
                cpu.pc=return_to_exit;
            }
            continue;
        }
        cpu.step();
    }
    if(exiting && cpu.pc==return_to_exit && cpu.exit_handlers.empty()) return *exiting;
    throw std::runtime_error("PPU instruction limit");
}
}
