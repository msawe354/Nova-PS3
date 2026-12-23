#ifdef NOVA_OPEN_WORD_WATCH
#include "WordWatch.hpp"
#endif
#include "jit/JITManager.hpp"
#ifdef NOVA_NATIVE_VDEC
#include "hle/media/GuestVdec.hpp"
#endif
#include "audio/AudioTiming.hpp"
#include "core/Emulator.hpp"
#include "diagnostics/HleTiming.hpp"
#include <string_view>
#include "kernel/LV2Kernel.hpp"
#include "hle/storage/SaveSession.hpp"
#include "hle/system/SysutilCallback.hpp"
#include "storage/trophies/TrophyDatabase.hpp"
#include "rsx/RSXContext.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
namespace nova {
void stop_motors(Ppu&);
unsigned execute(Ppu& cpu,unsigned budget,const HybridModuleManager* modules,RuntimeStats* stats) try {
    struct StopFeedback {Ppu& p; ~StopFeedback(){stop_motors(p);}} feedback{cpu};
    struct ReportHle {
        HleTiming timing;
        const char* flag=std::getenv("NOVA_HLE_TIMING");
        bool enabled=flag && std::string_view(flag)=="1";
        ~ReportHle(){if(enabled) timing.print(stderr);}
    } hle_report;
    auto* hle_timer=hle_report.enabled?&hle_report.timing:nullptr;
    Lv2 kernel;
    JITManager jit;
    struct ProfileJit {
        RuntimeStats collected;
        bool enabled=std::getenv("NOVA_JIT_STATS")!=nullptr;
        ~ProfileJit() {
            if(enabled) std::fprintf(stderr,"PPU native instructions: %llu; display checks: %u\n",
                static_cast<unsigned long long>(collected.compiled_steps),collected.display_polls);
        }
    } jit_profile;
    const auto option=std::getenv("NOVA_JIT");
#ifdef NOVA_OPEN_WORD_WATCH
    std::optional<OpenWordWatch> watch;
    OpenWordWatch::setup(watch,cpu);
    const bool allow_native=!watch;
#else
    constexpr bool allow_native=true;
#endif
    const bool native=allow_native && JITManager::supported() && (!option || std::string_view(option)!="0");
    const bool trace=std::getenv("NOVA_TRACE")!=nullptr;
    const auto start_budget=budget;
    const bool profile=std::getenv("NOVA_HLE_PROFILE")!=nullptr;
    auto last=thread_clock();
    std::map<uint32_t,unsigned> samples;
    std::optional<unsigned> exiting;
    constexpr uint64_t return_to_exit=0xfffffffc;
    while(budget) {
        bool elapsed_wait=false;
        if(!exiting) {
            if(cpu.pc==ThreadState::return_pc && !cpu.ended) cpu.threads.finish(cpu);
            if(cpu.ended && cpu.threads.other.empty()) return unsigned(cpu.exit_code);
            if(cpu.threads.reschedule || (!cpu.threads.other.empty() && ++cpu.threads.slice>=256))
                elapsed_wait=cpu.threads.schedule(cpu,&budget);
            // A parked callback worker may have been released by a different PPU.
            // The selected return trampoline must be handled before fetching code.
            if(cpu.pc==ThreadState::return_pc && !cpu.ended) continue;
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
#ifdef NOVA_NATIVE_VDEC
        if(cpu.pc==vdec_callback_return){resume_vdec_callback(cpu);--budget;continue;}
#endif
        if(cpu.pc==sysutil_return_pc) { resume_sysutil(cpu); --budget; continue; }
        if(cpu.pc==save_return_pc) { resume_save(cpu); --budget; continue; }
        if(cpu.pc==trophy_return_pc) { resume_trophy(cpu); --budget; continue; }
        if(!exiting && cpu.sysutil.gcm.context) {
            if(cpu.pc==rsx::callback_return) {rsx::service_display(cpu,0);--budget;continue;}
            // Guest time can advance while the PPU is asleep without retiring
            // instructions. Coalesce with the ordinary instruction checkpoint.
            if(elapsed_wait || !(budget&511)) {
                if(stats) ++stats->display_polls;
                if(jit_profile.enabled) ++jit_profile.collected.display_polls;
                rsx::service_display(cpu,thread_clock());
            }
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
#ifdef NOVA_OPEN_WORD_WATCH
        const auto origin_pc=cpu.pc;
        const auto origin_id=cpu.id;
        // Device ticks and scheduling precede this boundary; this PC is
        // observation context only, not a claimed writer for service changes.
        if(watch)watch->observe("between-steps",origin_pc,origin_id);
#endif
        if(modules && modules->invoke(cpu,hle_timer)) {
#ifdef NOVA_OPEN_WORD_WATCH
            if(watch)watch->observe("hle-changed",origin_pc,origin_id);
#endif
            if(cpu.sysutil.process_exit) {
                exiting=cpu.sysutil.process_exit;
                cpu.sysutil.process_exit.reset();
                cpu.pc=return_to_exit;
            }
            --budget;
            continue;
        }
        if(native && !kernel.raw_limit && cpu.threads.other.empty() && !cpu.sysutil.scheduler &&
           (!trace || start_budget-budget>=180)) {
            // Observe audio/video/profile service checkpoints even when a
            // counted guest loop can run thousands of instructions at once.
            const unsigned ticks=budget%512?budget%512:512;
            const bool services=profile || cpu.sysutil.audio.initialized || bool(cpu.sysutil.gcm.context);
            const auto run_budget=services?std::min(budget,ticks):budget;
            const auto window=modules?modules->instructions_before_import(cpu.pc,32):32;
            if(auto n=jit.run(cpu,run_budget,window)) {
                if(stats) stats->compiled_steps+=n;
                if(jit_profile.enabled) jit_profile.collected.compiled_steps+=n;
                budget-=n;
                continue;
            }
        }
        --budget;
        const auto instruction=cpu.fetch(cpu.pc);
        if(instruction==0x44000002) {
            auto status=kernel.dispatch(cpu);
#ifdef NOVA_OPEN_WORD_WATCH
            if(watch)watch->observe("syscall-changed",origin_pc,origin_id);
#endif
            cpu.pc+=4;
            if(status) {
                if(cpu.gpr[11]!=3 || cpu.exit_handlers.empty()) return *status;
                exiting=status;
                cpu.pc=return_to_exit;
            }
            continue;
        }
#ifdef NOVA_OPEN_WORD_WATCH
        const auto word_access=watch?watch->classify(instruction):OpenWordWatch::Access::other;
#endif
        cpu.step_fetched(instruction);
#ifdef NOVA_OPEN_WORD_WATCH
        if(watch)watch->observe("ppu-changed",origin_pc,origin_id,word_access);
#endif
    }
    if(exiting && cpu.pc==return_to_exit && cpu.exit_handlers.empty()) return *exiting;
    throw std::runtime_error("PPU instruction limit");
} catch(const std::out_of_range& error) {
    // Report guest execution context without copying guest code or data.
    std::string detail=std::string(error.what())+" (PPU thread="+std::to_string(cpu.id)+
        " pc="+std::to_string(cpu.pc);
    if((cpu.pc&3) || !cpu.can_fetch(cpu.pc)) detail+=" fetch";
    else {
        auto word=cpu.fetch(cpu.pc);
        auto op=word>>26;
        detail+=" opcode="+std::to_string(op);
        auto a=(word>>16)&31;
        auto base=a?cpu.gpr[a]:0;
        if(op==31) detail+=" xo="+std::to_string((word>>1)&1023);
        if((op>=32 && op<=55) || op==58 || op==62) {
            auto disp=int16_t(op>=58?word&0xfffc:word);
            auto target=base+disp;
            detail+=(op==58 || op==46 || (op<56 && !(op&4)))?" read":" write";
            detail+=" ea="+std::to_string(target);
        }
    }
    throw std::out_of_range(detail+")");
}
}
