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
#include <array>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
namespace nova {
void stop_motors(Ppu&);
namespace {
struct PpuDiagnosticTrace {
    struct Instruction { uint64_t pc=0; uint32_t word=0; };
    struct Origin {
        bool confirmed=false;
        uint64_t pc=0;
        bool load=false;
        uint64_t source=0;
    };
    struct Thread {
        const Ppu* owner=nullptr;
        std::array<Instruction,32> instructions{};
        std::array<Origin,32> origins{};
        size_t next=0,count=0;
    };
    struct Effect {
        std::array<int,2> registers{-1,-1};
        std::array<uint64_t,2> sources{};
        std::array<bool,2> loads{};
        unsigned count=0;
        bool known=true;
        void write(unsigned reg,bool from_load=false,uint64_t source=0) {
            if(reg>=32) return;
            if(count==registers.size()) { known=false; return; }
            registers[count]=int(reg);
            loads[count]=from_load;
            sources[count]=source;
            ++count;
        }
    };
    bool enabled=false;
    bool was_enabled=false;
    bool faulted_lwz=false;
    std::unordered_map<unsigned,Thread> threads;

    void start(bool requested) {
        enabled=requested;
        faulted_lwz=false;
        if(!requested || !was_enabled) threads.clear();
        was_enabled=requested;
    }
    Thread& get(Ppu& cpu) {
        auto& thread=threads[cpu.id];
        if(thread.owner!=&cpu) {
            thread=Thread{};
            thread.owner=&cpu;
        }
        return thread;
    }
    void retire(Ppu& cpu,uint64_t pc,uint32_t word,const Effect& effect) {
        auto& thread=get(cpu);
        thread.instructions[thread.next]={pc,word};
        thread.next=(thread.next+1)%thread.instructions.size();
        thread.count=std::min(thread.count+1,thread.instructions.size());
        if(!effect.known) {
            thread.origins={};
            return;
        }
        for(unsigned i=0;i<effect.count;++i)
            thread.origins[effect.registers[i]]={true,pc,effect.loads[i],effect.sources[i]};
    }
    void invalidate(Ppu& cpu) {
        if(enabled) get(cpu).origins={};
    }
    static Effect describe(Ppu& cpu,uint32_t word) {
        Effect effect;
        auto primary=word>>26;
        unsigned t=(word>>21)&31,a=(word>>16)&31,b=(word>>11)&31;
        auto base=a?cpu.gpr[a]:0;
        auto immediate=int16_t(word);
        auto xo=(word>>1)&1023;
        switch(primary) {
        case 4: case 10: case 11: case 16: case 18: case 19:
        case 36:
            return effect;
        case 37:
            effect.write(a);
            return effect;
        case 7: case 8: case 12: case 13: case 14: case 15:
            effect.write(t);
            return effect;
        case 24: case 25: case 26: case 27: case 28: case 29: case 30:
            effect.write(a);
            return effect;
        case 32:
            effect.write(t,true,base+immediate);
            return effect;
        case 33:
            effect.write(t,true,base+immediate);
            effect.write(a);
            return effect;
        case 34: case 35: case 40: case 41: case 42: case 43:
            effect.write(t,true,base+immediate);
            if(primary&1) effect.write(a);
            return effect;
        case 38: case 39: case 44: case 45:
            if(primary&1) effect.write(a);
            return effect;
        case 48: case 49: case 50: case 51:
        case 52: case 53: case 54: case 55:
            if(primary&1) effect.write(a);
            return effect;
        case 58: {
            auto displacement=int16_t(word&0xfffc);
            effect.write(t,true,base+displacement);
            if(word&1) effect.write(a);
            return effect;
        }
        case 62:
            if(word&1) effect.write(a);
            return effect;
        case 31:
            if(xo>=535 && xo<=759 && (xo&31)==23) {
                if(((xo-535)/32)&1) effect.write(a);
                return effect;
            }
            if(xo==53 || xo==181 || xo==55 || xo==183 || xo==119 || xo==247 ||
               xo==279 || xo==311 || xo==343 || xo==375 || xo==407 || xo==439 ||
               xo==341 || xo==373 || xo==534 || xo==662 || xo==790 || xo==918) {
                bool update=xo&32,write=xo&128;
                if(!write) effect.write(t,true,base+cpu.gpr[b]);
                if(update) effect.write(a);
                return effect;
            }
            if(xo==20 || xo==84 || xo==150 || xo==214) {
                if(xo==20 || xo==84) effect.write(t,true,base+cpu.gpr[b]);
                return effect;
            }
            if(xo==9 || xo==73 || xo==75 || xo==457 || xo==459 ||
               xo==489 || xo==491 || xo==233 || xo==235 || xo==11 ||
               (xo&511u)==266 || (xo&511u)==40 || (xo&511u)==104 ||
               (xo&511u)==10 || (xo&511u)==8 || (xo&511u)==138 ||
               (xo&511u)==136 || (xo&511u)==202 || (xo&511u)==200 ||
               (xo&511u)==234 || (xo&511u)==232) {
                effect.write(t);
                return effect;
            }
            if(xo==824 || xo==792 || xo==794 || xo==826 || xo==827 ||
               xo==24 || xo==536 || xo==27 || xo==539 || xo==124 ||
               xo==60 || xo==26 || xo==58 || xo==986 || xo==922 ||
               xo==954 || xo==444 || xo==316 || xo==28 || xo==284 ||
               xo==412 || xo==476) {
                effect.write(a);
                return effect;
            }
            if(xo==87 || xo==21 || xo==23 || xo==371 || xo==19) {
                effect.write(t,xo==87 || xo==21 || xo==23,
                    xo==87 ? base+cpu.gpr[b] :
                    xo==21 ? base+cpu.gpr[b] :
                    xo==23 ? base+cpu.gpr[b] : 0);
                return effect;
            }
            if(xo==339 || xo==467) {
                auto spr=a+32*b;
                if((xo==339 && (spr==1 || spr==8 || spr==9))) effect.write(t);
                return effect;
            }
            effect.known=false;
            return effect;
        default:
            effect.known=false;
            return effect;
        }
    }
};
thread_local PpuDiagnosticTrace ppu_diagnostics;

void append_diagnostic(std::string& detail,Ppu& cpu,uint32_t word) {
    auto& thread=ppu_diagnostics.get(cpu);
    unsigned base_register=(word>>16)&31;
    detail+=" base=r"+std::to_string(base_register);
    detail+=" zero="+std::string((!base_register || cpu.gpr[base_register]==0)?"yes":"no");
    if(!base_register || !thread.origins[base_register].confirmed) {
        detail+=" last-write=unknown source=unknown";
    } else {
        auto& origin=thread.origins[base_register];
        detail+=" last-write-pc="+std::to_string(origin.pc);
        detail+=origin.load?" source-load=":" source=not-load";
        if(origin.load) detail+=std::to_string(origin.source);
    }
    detail+=" trace=[";
    auto oldest=(thread.next+thread.instructions.size()-thread.count)%thread.instructions.size();
    for(size_t i=0;i<thread.count;++i) {
        if(i) detail+=",";
        auto& instruction=thread.instructions[(oldest+i)%thread.instructions.size()];
        detail+=std::to_string(instruction.pc)+":"+std::to_string(instruction.word);
    }
    detail+="]";
}
}
unsigned execute(Ppu& cpu,unsigned budget,const HybridModuleManager* modules,RuntimeStats* stats) try {
    auto diagnostic_flag=std::getenv("NOVA_PPU_DIAGNOSTICS");
    ppu_diagnostics.start(diagnostic_flag && std::string_view(diagnostic_flag)=="1");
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
    const bool native=JITManager::supported() && (!option || std::string_view(option)!="0");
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
            if(cpu.pc==ThreadState::return_pc && !cpu.ended) {
                ppu_diagnostics.invalidate(cpu);
                cpu.threads.finish(cpu);
            }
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
        if(cpu.pc==vdec_callback_return){ppu_diagnostics.invalidate(cpu);resume_vdec_callback(cpu);--budget;continue;}
#endif
        if(cpu.pc==sysutil_return_pc) { ppu_diagnostics.invalidate(cpu); resume_sysutil(cpu); --budget; continue; }
        if(cpu.pc==save_return_pc) { ppu_diagnostics.invalidate(cpu); resume_save(cpu); --budget; continue; }
        if(cpu.pc==trophy_return_pc) { ppu_diagnostics.invalidate(cpu); resume_trophy(cpu); --budget; continue; }
        if(!exiting && cpu.sysutil.gcm.context) {
            if(cpu.pc==rsx::callback_return) {ppu_diagnostics.invalidate(cpu);rsx::service_display(cpu,0);--budget;continue;}
            // Guest time can advance while the PPU is asleep without retiring
            // instructions. Coalesce with the ordinary instruction checkpoint.
            if(elapsed_wait || !(budget&511)) {
                if(stats) ++stats->display_polls;
                if(jit_profile.enabled) ++jit_profile.collected.display_polls;
                ppu_diagnostics.invalidate(cpu);
                rsx::service_display(cpu,thread_clock());
            }
        }
        if(exiting && cpu.pc==return_to_exit) {
            if(cpu.exit_handlers.empty()) return *exiting;
            auto descriptor=cpu.exit_handlers.back();
            cpu.exit_handlers.pop_back();
            ppu_diagnostics.invalidate(cpu);
            cpu.pc=cpu.load(descriptor);
            cpu.gpr[2]=cpu.load(descriptor+4);
            cpu.lr=return_to_exit;
        }
        for(unsigned i=0;i<kernel.raw_limit;++i)
            if(kernel.raw[i]) kernel.raw[i]->tick(&cpu);
        if(trace && start_budget-budget<180) std::fprintf(stderr,"%x %08x %x %x %x %x %x %x\n",
            unsigned(cpu.pc),cpu.fetch(cpu.pc),unsigned(cpu.gpr[1]),unsigned(cpu.gpr[2]),
            unsigned(cpu.gpr[3]),unsigned(cpu.gpr[4]),unsigned(cpu.gpr[9]),unsigned(cpu.gpr[31]));
        bool invoked=false;
        try {
            invoked=modules && modules->invoke(cpu,hle_timer);
        } catch(const std::out_of_range&) {
            ppu_diagnostics.invalidate(cpu);
            throw;
        }
        if(invoked) {
            ppu_diagnostics.invalidate(cpu);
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
            unsigned n=0;
            try {
                n=jit.run(cpu,run_budget,window);
            } catch(const std::out_of_range&) {
                ppu_diagnostics.invalidate(cpu);
                throw;
            }
            if(n) {
                ppu_diagnostics.invalidate(cpu);
                if(stats) stats->compiled_steps+=n;
                if(jit_profile.enabled) jit_profile.collected.compiled_steps+=n;
                budget-=n;
                continue;
            }
        }
        --budget;
        const auto instruction_pc=cpu.pc;
        const auto instruction=cpu.fetch(cpu.pc);
        if(instruction==0x44000002) {
            std::optional<unsigned> status;
            try {
                status=kernel.dispatch(cpu);
            } catch(const std::out_of_range&) {
                ppu_diagnostics.invalidate(cpu);
                throw;
            }
            ppu_diagnostics.invalidate(cpu);
            cpu.pc+=4;
            if(status) {
                if(cpu.gpr[11]!=3 || cpu.exit_handlers.empty()) return *status;
                exiting=status;
                cpu.pc=return_to_exit;
            }
            continue;
        }
        auto effect=ppu_diagnostics.enabled?
            PpuDiagnosticTrace::describe(cpu,instruction):PpuDiagnosticTrace::Effect{};
        try {
            cpu.step_fetched(instruction);
        } catch(const std::out_of_range&) {
            ppu_diagnostics.faulted_lwz=ppu_diagnostics.enabled && (instruction>>26)==32;
            throw;
        }
        if(ppu_diagnostics.enabled)
            ppu_diagnostics.retire(cpu,instruction_pc,instruction,effect);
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
            if(ppu_diagnostics.enabled && ppu_diagnostics.faulted_lwz && op==32)
                append_diagnostic(detail,cpu,word);
        }
    }
    throw std::out_of_range(detail+")");
}
}
