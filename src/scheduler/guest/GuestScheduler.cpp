#include "cpu/ppu/PPUTls.hpp"
#include "cpu/ppu/GuestFunctionEntry.hpp"
#include "cpu/ppu/PPU.hpp"
#include "audio/AudioTiming.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <algorithm>
#include <thread>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdlib>
#include <cstring>
#endif
#include "kernel/synchronization/GuestSpinlock.hpp"
#include "spu/RawSPU.hpp"

namespace nova {
namespace {
// A private timer wakes the scheduling thread, not the virtual clock. Never
// change the system timer resolution or introduce a busy wait.
void sleep_to_guest_deadline(uint64_t wake,uint64_t now) {
#if defined(_WIN32) && defined(CREATE_WAITABLE_TIMER_HIGH_RESOLUTION)
    struct PrivateTimer {
        HANDLE handle=nullptr;
        PrivateTimer() {
            const auto mode=std::getenv("NOVA_WIN_TIMER");
            if(!mode || std::strcmp(mode,"standard")!=0)
                handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                              TIMER_MODIFY_STATE|SYNCHRONIZE);
        }
        ~PrivateTimer() { if(handle) CloseHandle(handle); }
    };
    static thread_local PrivateTimer timer;
    now=thread_clock(); // First-time creation can itself take time.
    if(now>=wake) return;
    if(timer.handle) {
        LARGE_INTEGER due{};
        due.QuadPart=-static_cast<LONGLONG>((wake-now)*10); // relative 100-ns units, max 1 s
        if(SetWaitableTimer(timer.handle,&due,0,nullptr,nullptr,FALSE) &&
           WaitForSingleObject(timer.handle,INFINITE)==WAIT_OBJECT_0) return;
        // Failure is not a guest wakeup. Use only the remaining duration.
        now=thread_clock();
        if(now>=wake) return;
    }
#endif
    std::this_thread::sleep_for(std::chrono::microseconds(wake-now));
}
}
void GuestScheduler::create(Ppu& p) {
    auto& r=p.gpr;
    auto out=r[3],descriptor=r[4],arg=r[5],priority=r[6],size=r[7],flags=r[8];
    if(!out || !descriptor || !size || size>p.memory.size() || priority>3071 || flags>1) {
        r[3]=0x80010002;return;
    }
    p.translate(out,8,MemoryManager::Write);
    const auto target=guest_function_entry(p,descriptor);
    if(!target) {r[3]=0x80010002;return;}
    ThreadState child;
    child.pc=target->entry;
    child.gpr[2]=target->toc;
    child.gpr[3]=arg;
    child.lr=ThreadState::return_pc;
    child.joinable=flags&1;
    child.priority=priority;
    child.stack_size=(size+65535)&~65535ull;
    child.stack=p.pages.allocate(child.stack_size,65536);
    if(!child.stack) {r[3]=0x80010004;return;}
    std::fill_n(p.memory.data()+child.stack,child.stack_size,0);
    child.gpr[1]=child.stack+child.stack_size-256;
    child.tls=p.tls;
    child.tls.thread_pointer=0;
    try {
        if(!try_setup_static_tls(p,child)) {
            p.pages.release(child.stack);
            r[3]=0x80010004; // same guest ENOMEM as stack allocation failure
            return;
        }
    } catch(...) {p.pages.release(child.stack);throw;}
    child.id=++serial;
    p.store(out,0);p.store(out+4,child.id);
    other.emplace(child.id,std::move(child));
    r[3]=0;
}
void GuestScheduler::finish(Ppu& p) {
    p.ended=true;
    p.exit_code=p.gpr[3];
    if(p.stack) p.pages.release(p.stack);
    if(p.tls.thread_pointer) p.pages.release(p.tls.thread_pointer-ppu_tp_bias-tls_block_offset(p.tls.alignment));
    reschedule=true;
}
void GuestScheduler::join(Ppu& p) {
    auto& r=p.gpr;
    auto it=other.find(r[3]);
    if(r[3]>UINT32_MAX || it==other.end() || !it->second.joinable) {r[3]=0x80010005;return;}
    if(r[4]) p.translate(r[4],8,MemoryManager::Write);
    p.joining=r[3]; p.join_result=r[4]; r[3]=0;
    it->second.joinable=false;
    reschedule=true;
}
bool GuestScheduler::schedule(Ppu& p,unsigned* budget) {
    reschedule=false;slice=0;
    bool elapsed_wait=false;
    auto last=p.id;
    if(!p.ended || p.joinable || std::ranges::any_of(other,[&](auto& x){return x.second.joining==last;}))
        other[last]=static_cast<ThreadState&>(p);
    p.reserved.reset();
    for(;;) {
        const auto now=thread_clock();
        auto wake=UINT64_MAX;
        const bool feed_audio=p.event_queues.has_audio_subscribers() &&
            std::ranges::any_of(other,[&](const auto& entry) {
            const auto& thread=entry.second;
            return !thread.ended && thread.queue_wait && p.event_queues.drives_audio(thread.queue_wait);
        });
        // Host playback also needs to advance when the only PPU is asleep on
        // a timer or an unrelated finite event wait (no audio subscription).
        if(feed_audio || (elapsed_wait && p.sysutil.audio.sink)) advance_audio(p,now);
        const auto audio_wake=feed_audio?next_audio_block(p):UINT64_MAX;
        auto best=other.end();
        bool waiting_for_spu=false,waiting_for_spin=false;
        for(auto it=other.begin();it!=other.end();++it) {
            auto& t=it->second;
            if(t.ended) continue;
            if(semaphores.blocked(t,now,wake) || kernel_mutexes.blocked(t,now,wake)) continue;
            if(t.spin_word && !guest_spinlock::available(p,t.spin_word)) {
                waiting_for_spin=true;
                continue;
            }
            if(t.queue_wait && p.event_queues.waiting(t,now)) {
                wake=std::min(wake,t.queue_until);
                if(p.event_queues.drives_audio(t.queue_wait)) wake=std::min(wake,audio_wake);
                continue;
            }
            if(p.sysutil.scheduler && (!p.sysutil.scheduler->event_ready(p,t.id) ||
                                       !p.sysutil.scheduler->queue_ready(p,t.id) ||
                                       !p.sysutil.scheduler->tasks_ready(p,t.id))) {
                waiting_for_spu=true;
                continue;
            }
            if(t.joining && !other.at(t.joining).ended) continue;
            if(t.deadline && !t.condition && !t.mutex) {
                if(now<t.deadline) {wake=std::min(wake,t.deadline);continue;}
                t.deadline=0;
                elapsed_wait=true;
            }
            if(t.deadline && now>=t.deadline) {
                if(!t.condition) t.mutex=0;
                t.condition=0; t.deadline=0;
                t.gpr[3]=0x8001000b;
            }
            if(t.deadline) wake=std::min(wake,t.deadline);
            if(t.condition) continue;
            if(t.mutex) {
                auto owner=p.load(t.mutex);
                if(!owner || owner==0xfffffffe || !p.load(t.mutex+16)) {
                    t.gpr[3]=0x80010005;
                    t.mutex=t.depth=0;
                    t.deadline=0;
                } else if(owner!=UINT32_MAX) continue;
            }
            if(best==other.end() || (best->first<=last && it->first>last)) best=it;
        }
        if(best!=other.end()) {
            static_cast<ThreadState&>(p)=best->second;
            other.erase(best);
            if(p.joining) {
                auto result=other.at(p.joining).exit_code;
                other.erase(p.joining);p.joining=0;
                if(p.join_result) {
                    p.store(p.join_result,result>>32);
                    p.store(p.join_result+4,result);
                }
            }
            if(p.spin_word) {
                guest_spinlock::claim(p,p.spin_word);
                p.spin_word=0;
            }
            if(p.mutex) {
                p.store(p.mutex,p.id);p.store(p.mutex+12,p.depth);
                p.mutex=p.depth=0;p.deadline=0;
            }
            return elapsed_wait;
        }
        // A co-operating SPU may release the word by guest DMA even if
        // all PPUs are blocked. Give devices bounded execution, never a
        // host busy wait over unchanged RAM.
        if(waiting_for_spin && budget) {
            bool progressed=false;
            if(p.sysutil.scheduler && p.sysutil.scheduler->active) {
                p.sysutil.scheduler->tick(&p);progressed=true;
            }
            for(auto& region:p.raw_spu) {
                auto* raw=dynamic_cast<RawSpu*>(region.get());
                if(raw && raw->running){raw->tick(&p);progressed=true;}
            }
            if(progressed) {
                if(*budget<=1)throw std::runtime_error("guest spinlock wait exhausted instruction budget");
                --*budget;continue;
            }
        }
        if(waiting_for_spu && p.sysutil.scheduler->active && budget) {
            if(*budget<=1) throw std::runtime_error("SPURS event wait exhausted instruction budget");
            --*budget;
            p.sysutil.scheduler->tick(&p);
            continue;
        }
        if(wake==UINT64_MAX) throw std::runtime_error("no runnable guest PPU thread");
        if(wake<=now) continue;
        if(wake-now>1000000) throw std::runtime_error("guest wait exceeds scheduler time slice");
        if(p.sysutil.audio.sink) {
            const auto output=next_audio_block(p);
            if(output<=now) { advance_audio(p,now);continue; }
            wake=std::min(wake,output);
        }
        sleep_to_guest_deadline(wake,now);
        elapsed_wait=true;
    }
}
}
