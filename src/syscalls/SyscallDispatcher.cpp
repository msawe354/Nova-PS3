#include "kernel/LV2Kernel.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
uint32_t disc_call(Ppu&,uint32_t);
uint32_t current_time(Ppu&);
uint32_t local_timezone(Ppu&);
uint32_t tty_write(Ppu&);
std::optional<unsigned> Lv2::dispatch(Ppu& cpu) {
        auto& r=cpu.gpr;
        switch(r[11]) {
        case 100:case 101:case 102:case 103:case 104:
            r[3]=cpu.threads.kernel_mutexes.syscall(cpu,uint32_t(r[11]));return {};
        case 90:case 91:case 92:case 93:case 94:case 114:
            r[3]=cpu.threads.semaphores.syscall(cpu,uint32_t(r[11]));return {};
        case 403:r[3]=tty_write(cpu);return {};
        case 43: cpu.threads.reschedule=true; r[3]=0;return {};
        case 44: cpu.threads.join(cpu);return {};
        case 45: { // sys_ppu_thread_detach
            auto& others=cpu.threads.other;
            auto it=others.find(uint32_t(r[3]));
            ThreadState* thread=r[3]==cpu.id?static_cast<ThreadState*>(&cpu):
                (r[3]<=UINT32_MAX && it!=others.end()?&it->second:nullptr);
            if(!thread) {r[3]=0x80010005;return {};}
            if(!thread->joinable) {r[3]=0x80010002;return {};}
            thread->joinable=false;
            // Exit already released the stack and TLS. Only an unclaimed
            // join record can be reclaimed here.
            if(thread!=&cpu && thread->ended) others.erase(it);
            r[3]=0;
            return {};
        }
        case 46: { // sys_ppu_thread_get_join_state
            try {
                if(!r[3]) {r[3]=0x8001000d;return {};}
                cpu.store(r[3],cpu.joinable?1:0);
                r[3]=0;
            } catch(const std::out_of_range&) {r[3]=0x8001000d;}
            return {};
        }
        case 49: {
            auto out=r[3];
            if(!out || !cpu.stack) { r[3]=0x8001000d;return {}; }
            cpu.translate(out,8,MemoryManager::Write);
            cpu.store(out,cpu.stack); cpu.store(out+4,cpu.stack_size); r[3]=0;
            return {};
        }
        case 184: case 187: case 188: {
            auto& scheduler=cpu.sysutil.scheduler;
            auto* worker=scheduler?scheduler->find(r[3]):nullptr;
            if(!worker) {r[3]=0x80010005; return {};}
            const auto arg=r[4];
            if(r[11]==184) {
                if(arg>1) {r[3]=0x80010002; return {};}
                worker->spu.notify_signal(unsigned(arg),uint32_t(r[5]));
            } else if(r[11]==187) {
                if(arg>3) {r[3]=0x80010002; return {};}
                worker->spu.signals.config=uint32_t(arg);
            } else {
                if(!arg) {r[3]=0x8001000d; return {};}
                try {
                    cpu.translate(arg,8,MemoryManager::Write); // preflight both halves of BE u64
                    cpu.store(arg,0);
                    cpu.store(arg+4,worker->spu.signals.config);
                } catch(const std::out_of_range&) {r[3]=0x8001000d; return {};}
            }
            r[3]=0;return {};
        }
        case 190: {
            auto& scheduler=cpu.sysutil.scheduler;
            auto worker=scheduler?scheduler->find(r[3]):nullptr;
            r[3]=!worker?0x80010005:worker->spu.send(uint32_t(r[4]))?0:0x8001000a;
            return {};
        }
        case 47: case 48: {
            ThreadState* target=&cpu;
            if(r[3]!=cpu.id) {
                auto it=cpu.threads.other.find(uint32_t(r[3]));
                if(r[3]>UINT32_MAX || it==cpu.threads.other.end()) {r[3]=0x80010005;return {};}
                target=&it->second;
            }
            if(r[11]==47) {
                if(r[4]>3071) {r[3]=0x80010002;return {};}
                target->priority=uint32_t(r[4]);
            } else {
                if(!r[4]) {r[3]=0x8001000d;return {};}
                try {cpu.store(r[4],target->priority);}
                catch(const std::out_of_range&) {r[3]=0x8001000d;return {};}
            }
            r[3]=0;
            return {};
        }
        case 129:case 130:case 133:
            r[3]=cpu.event_queues.syscall(cpu,r[11]);
            return {};
        case 141:case 142: {
            auto now=thread_clock();
            auto scale=r[11]==141?1ull:1000000ull;
            if(r[3]>(UINT64_MAX-now)/scale) {r[3]=0x80010002;return {};}
            cpu.deadline=r[3]?now+r[3]*scale:0;
            cpu.threads.reschedule=true;
            r[3]=0;
            return {};
        }
        case 145: r[3]=current_time(cpu); return {};
        case 144: r[3]=local_timezone(cpu); return {};
        case 330: case 331: case 337:
            r[3]=mapper_call(cpu);
            return {};
        case 165: case 170: case 171: case 172: case 173: case 178:
            r[3]=spu_group_call(cpu);return {};
        case 169: case 160: case 161: case 163: case 196: case 197:
            r[3]=spu_call(cpu);
            return {};
        case 801: case 802: case 803: case 804: case 805: case 806: case 807:
        case 808: case 809: case 811: case 812: case 813: case 814: case 818: case 820: case 831: case 832: case 834:
            r[3]=disc_call(cpu,r[11]);
            return {};
        case 147: r[3]=79800000; return {};
        case 1: r[3]=pid; return {}; // process_getpid
        case 3: return unsigned(r[3]); // process_exit
        case 41:
            if(cpu.threads.other.empty()) return unsigned(r[3]);
            cpu.threads.finish(cpu);
            return {};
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
