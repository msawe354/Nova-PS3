#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include "kernel/LV2Kernel.hpp"
#include "hle/storage/SaveSession.hpp"
#include "storage/trophies/TrophyDatabase.hpp"
#include "rsx/RSXContext.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <cstdio>
#include <cstdlib>
namespace nova {
void advance_audio(Ppu&,uint64_t now);
void stop_motors(Ppu&);
unsigned execute(Ppu& cpu,unsigned budget, const HybridModuleManager* modules) {
    struct StopFeedback {Ppu& p; ~StopFeedback(){stop_motors(p);}} feedback{cpu};
    Lv2 kernel;
    JITManager jit;
    const bool trace=std::getenv("NOVA_TRACE")!=nullptr;
    const auto start_budget=budget;
    const bool profile=std::getenv("NOVA_HLE_PROFILE")!=nullptr;
    auto last=thread_clock();
    std::map<uint32_t,unsigned> samples;
    std::optional<unsigned> exiting;
    constexpr uint64_t return_to_exit=0xfffffffc;
    while(budget) {
        if(!exiting) {
            if(cpu.pc==ThreadState::return_pc && !cpu.ended) cpu.threads.finish(cpu);
            if(cpu.ended && cpu.threads.other.empty()) return unsigned(cpu.exit_code);
            if(cpu.threads.reschedule || (!cpu.threads.other.empty() && ++cpu.threads.slice>=256))
                cpu.threads.schedule(cpu,&budget);
        }
        if(cpu.sysutil.scheduler) cpu.sysutil.scheduler->tick(&cpu,32);
        if(profile && !(budget&1023)) {
            ++samples[cpu.id];
            auto now=thread_clock();
            if(now-last>=10000000) {
                std::fprintf(stderr,"Scheduler steps=%u",start_budget-budget);
                for(auto [id,n]:samples) std::fprintf(stderr," thread%u=%u",id,n);
                for(auto& [id,t]:cpu.threads.other) {
                    if(t.ended || (t.condition && !t.deadline)) continue;
                    if(t.mutex && !t.condition) {
                        std::fprintf(stderr," mutex%u=owner%u",id,cpu.load(t.mutex));
                        continue;
                    }
                    std::fprintf(stderr," wait%u=%s",id,t.joining?"join":t.condition?"cond":
                        t.mutex?"mutex":t.deadline?"timer":"other");
                }
                std::fprintf(stderr,"\n");
                if(auto& spurs=cpu.sysutil.scheduler) for(auto& [base,g]:spurs->groups) {
                    std::fprintf(stderr,"SPURS active=%d",int(spurs->active));
                    for(auto& worker:g.workers) {
                        const char* status=!worker.running?"stopped":worker.spu.waiting?"blocked":
                            worker.taskset?"task":worker.idle_grant?"idle":"work";
                        std::fprintf(stderr," %s@%x",status,worker.spu.pc);
                    }
                    for(auto& [addr,event]:g.events) if(event.waiter) {
                        auto req=*event.waiter;
                        std::fprintf(stderr," event%u=%04x/%04x%s",req.thread,cpu.load(addr)>>16,
                            unsigned(req.mask),req.any?"any":"all");
                    }
                    for(auto& [addr,q]:g.queues) {
                        std::fprintf(stderr," queue=%u/%u",cpu.load(addr)>>16,cpu.load(addr+8)>>16);
                        for(auto& req:q.waiters) std::fprintf(stderr," %s%u",req.push?"push":"pop",req.thread);
                    }
                    std::fprintf(stderr,"\n");
                }
                samples.clear();last=now;
            }
        }
        if(cpu.sysutil.audio.initialized && !(budget&511)) advance_audio(cpu,thread_clock());
        if(cpu.pc==save_return_pc) { resume_save(cpu); --budget; continue; }
        if(cpu.pc==trophy_return_pc) { resume_trophy(cpu); --budget; continue; }
        if(!exiting && cpu.sysutil.gcm.context) {
            if(cpu.pc==rsx::callback_return) {rsx::service_display(cpu,0);--budget;continue;}
            if(!(budget&511)) rsx::service_display(cpu,thread_clock());
        }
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
            if(modules->invoke(cpu)) {
                if(cpu.sysutil.process_exit) {
                    exiting=cpu.sysutil.process_exit;
                    cpu.sysutil.process_exit.reset();
                    cpu.pc=return_to_exit;
                }
                --budget;
                continue;
            }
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
