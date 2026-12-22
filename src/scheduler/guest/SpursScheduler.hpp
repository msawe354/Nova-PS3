#pragma once
#include "spu/SPU.hpp"
#include <map>
#include <cstdio>
#include <cstdlib>

namespace nova {
struct SpursScheduler {
    struct Worker {
        uint32_t id;
        Spu spu;
        bool running{};
        int workload=-1;
        // A ready task may borrow a worker granted for idle processing.
        // Keep its workload live, including LS, channels and register state.
        bool idle_grant{};
        uint32_t idle_ticks{};
        std::optional<Spu> suspended;
        uint32_t taskset{},task_id{};
        unsigned traced{};
        // SNRs belong to the externally addressed worker ID, not the task.
        // Keep channel payload/count and independently acknowledged edges together.
        static void retain_signals(Spu& to,const Spu& from) {
            constexpr uint32_t signal_events=0x300;
            to.signals=from.signals;
            to.events=(to.events&~signal_events)|(from.events&signal_events);
        }
    };
    struct Group {
        struct EventFlag {
            uint32_t taskset{},clear_mode{},direction{};
            bool attached{};
            struct Wait { uint32_t thread,output; uint16_t mask; bool any; };
            std::optional<Wait> waiter;
        };
        std::map<uint32_t,EventFlag> events;
        struct Queue {
            uint32_t taskset,buffer,size,depth,direction;
            bool attached{};
            struct Wait { uint32_t thread, buffer; bool push; };
            std::deque<Wait> waiters;
        };
        std::map<uint32_t,Queue> queues;
        struct Taskset {
            struct Task {
                enum class State { Ready, Running, Done } state=State::Ready;
                uint32_t entry{},context{},context_size{},exit_code{};
                std::vector<uint8_t> image;
                Spu::Quad args{};
                uint32_t joiner{},result{};
                bool detached{};
            };
            std::map<uint32_t,Task> tasks;
            uint32_t joiner{};
            std::string name;
            uint64_t argument{};
            std::array<uint8_t,8> priorities{};
            uint32_t contention{};
            bool shutdown{};
        };
        std::map<uint32_t,Taskset> tasksets;
        struct Workload {
            std::string class_name,instance_name;
            uint32_t handler{},handler_arg{};
            std::vector<uint8_t> code;
            uint64_t data{};
            std::array<uint8_t,8> priority{};
            unsigned minimum{},maximum{},ready{},running{},idle_request{};
            bool shutdown{};
        };
        std::map<uint32_t,Workload> workloads;
        std::optional<uint32_t> flag_receiver;
        std::map<uint32_t,uint32_t> shutdown_waits;
        uint32_t id{},address{},priority{},ppu_priority{};
        bool exit_when_idle{};
        std::string name;
        std::vector<Worker> workers;
        bool busy() const {
            for(const auto& [address,q]:queues) if(q.attached || !q.waiters.empty()) return true;
            for(const auto& [address,flag]:events) if(flag.attached) return true;
            if(!tasksets.empty() || !workloads.empty()) return true;
            return std::ranges::any_of(workers,[](auto& w){return w.running;});
        }
    };
    // Plain LV2 thread groups use the same SPU interpreter and MFC peer
    // address space, but are not SPURS tasksets or guest-address-keyed groups.
    struct DirectThread {
        Worker worker{};
        std::vector<uint8_t> initial_ls;
        std::array<uint64_t,4> args{};
        uint32_t entry{};
        std::optional<uint32_t> exit_status;
    };
    struct DirectGroup {
        enum class State { created,running,suspended,ended,joined } state=State::created;
        std::vector<std::optional<DirectThread>> threads;
        uint32_t joiner{},cause{},status{};
        unsigned next_slot{}; // resume after a group yield without changing architectural SPU indexes
        uint64_t cause_out{},status_out{};
    };
    std::map<uint32_t,DirectGroup> direct;
    void tick_direct(Ppu*,unsigned);
    bool direct_ready(Ppu&,uint32_t);
    std::map<uint32_t,Group> groups;
    bool event_ready(Ppu& p,uint32_t thread);
    bool queue_ready(Ppu& p,uint32_t thread);
    void launch_tasks(Group& g);
    static constexpr uint32_t task_service_pc=0x2df0;
    void task_service(Ppu&,Group&,Worker&);
    bool tasks_ready(Ppu& p,uint32_t thread);
    bool active{};
    bool trace=std::getenv("NOVA_SPU_TRACE")!=nullptr;
    bool pace_idle=std::getenv("NOVA_SPURS_PACE_IDLE")!=nullptr;
    Worker* find(uint64_t id) {
        for(auto& [addr,group]:groups)
            for(auto& w:group.workers) if(w.id==id) return &w;
        for(auto& [groupid,g]:direct) for(auto& t:g.threads)
            if(t && t->worker.id==id)return &t->worker;
        return nullptr;
    }
    Worker* peer(const Spu& source,unsigned index) {
        for(auto& [addr,group]:groups)
            if(std::ranges::any_of(group.workers,[&](auto& w){return &w.spu==&source;}))
                return index<group.workers.size()?&group.workers[index]:nullptr;
        for(auto& [id,g]:direct) for(auto& t:g.threads)
            if(t && &t->worker.spu==&source)
                return index<g.threads.size() && g.threads[index]?&g.threads[index]->worker:nullptr;
        return nullptr;
    }
    void start(Worker& w,uint32_t pc) {
        if(w.running || pc>=w.spu.ls.size() || pc%4) throw std::runtime_error("invalid SPU dispatch");
        w.spu.pc=pc;
        w.spu.stopped=false;
        w.spu.waiting=false;
        w.running=active=true;
    }
    void dispatch(Group& g) {
        launch_tasks(g);
        constexpr uint32_t entry=0xa00;
        for(unsigned i=0;i<g.workers.size();i++) {
            auto& w=g.workers[i];
            if(w.running) continue;
            auto best=g.workloads.end();
            for(auto it=g.workloads.begin();it!=g.workloads.end();++it) {
                auto& job=it->second;
                if(!job.ready || job.shutdown || !job.priority[i] || job.running>=job.maximum) continue;
                if(best==g.workloads.end() || job.priority[i]>best->second.priority[i]) best=it;
            }
            // An idle request can use a worker only after all ready work is serviced.
            if(best==g.workloads.end()) {
                for(auto it=g.workloads.begin();it!=g.workloads.end();++it) {
                    auto& job=it->second;
                    if(job.shutdown || !job.priority[i] || job.running>=job.maximum ||
                       !job.idle_request) continue;
                    if(best==g.workloads.end() || job.priority[i]>best->second.priority[i]) best=it;
                }
            }
            if(best==g.workloads.end()) continue;
            auto& job=best->second;
            auto& s=w.spu;
            // Policy code reads a 64-bit group EA and its worker index from LS.
            auto store_word=[&](unsigned offset,uint32_t value) {
                for(unsigned j=0;j<4;j++) s.ls[offset+j]=uint8_t(value>>(24-8*j));
            };
            store_word(0x1c0,0);
            store_word(0x1c4,g.address);
            store_word(0x1c8,i);
            store_word(0x1dc,best->first);
            std::copy(job.code.begin(),job.code.end(),s.ls.begin()+entry);
            s.reg={};
            s.reg[1][0]=0x3fff0;
            s.reg[4]={uint32_t(job.data>>32),uint32_t(job.data),0,0};
            w.workload=best->first;
            w.idle_grant=!job.ready;
            w.idle_ticks=0;
            if(job.ready) --job.ready;
            else --job.idle_request;
            ++job.running;
            start(w,entry);
        }
    }
    void tick(Ppu* cpu=nullptr,unsigned task_quantum=1) {
        if(!active && (!cpu || std::ranges::none_of(groups,[](const auto& item) {
            return item.second.flag_receiver.has_value();
        }))) return;
        active=false;
        if(cpu && !direct.empty())tick_direct(cpu,task_quantum);
        for(auto& [addr,group]:groups) {
            if(cpu && group.flag_receiver && cpu->load(addr+0x100)==0) {
                auto& job=group.workloads.at(*group.flag_receiver);
                if(!job.shutdown && job.ready<255) ++job.ready;
                cpu->store(addr+0x100,UINT32_MAX);
            }
            bool redispatch=false;
            for(auto& w:group.workers) {
                if(!w.running) continue;
                // Long-lived idle grants share the interpreter with ready
                // tasks. Never skip an instruction or delay an active task.
                if(pace_idle && w.idle_grant && !w.taskset && w.workload>=0 &&
                   ++w.idle_ticks>4096 && (w.idle_ticks&7) && w.spu.inbox.empty() &&
                   !group.workloads.at(w.workload).shutdown && !group.workloads.at(w.workload).ready) {
                    active=true;
                    continue;
                }
                if(trace && w.traced<48 && &w==&group.workers.front()) {
                    std::fprintf(stderr,"SPU pc=%x opcode=%x r3=%x r4=%x\n",
                        w.spu.pc,w.spu.word(w.spu.pc)>>21,w.spu.reg[3][0],w.spu.reg[4][0]);
                    ++w.traced;
                }
                try {
                    // Let a task make bounded progress while the PPU is
                    // blocked on its group. Do not advance a suspended
                    // workload, a blocked channel or the next task.
                    unsigned count=1;
                    if(cpu && w.taskset && task_quantum>1 && !trace &&
                       std::ranges::any_of(group.events,[&](const auto& entry) {
                           auto& flag=entry.second;
                           return flag.waiter && (!flag.taskset || flag.taskset==w.taskset);
                       })) count=std::min(task_quantum,64u);
                    do {
                        if(cpu && w.taskset && w.spu.pc==task_service_pc &&
                           w.spu.word(0x2ec4)==task_service_pc) {
                            task_service(*cpu,group,w);
                            break;
                        }
                        w.spu.step(cpu);
                    } while(!w.spu.stopped && !w.spu.waiting && --count);
                }
                catch(const std::exception& e) {
                    throw std::runtime_error(std::string(e.what())+" at SPU PC "+std::to_string(w.spu.pc)+
                        " EA "+std::to_string(w.spu.mfc.ea)+" LSA "+std::to_string(w.spu.mfc.local)+
                        " bytes "+std::to_string(w.spu.mfc.size)+
                        " (worker "+std::to_string(w.id)+")");
                }
                w.running=!w.spu.stopped;
                redispatch|=!w.running;
                if(!w.running && w.taskset) {
                    if(trace) std::fprintf(stderr,"task stop worker=%u pc=%x code=%x\n",
                        w.id,w.spu.pc,w.spu.stop_code);
                    auto& tasks=group.tasksets.at(w.taskset).tasks;
                    auto& task=tasks.at(w.task_id);
                    task.exit_code=w.spu.reg[3][0];
                    task.state=Group::Taskset::Task::State::Done;
                    if(task.detached) tasks.erase(w.task_id);
                    w.taskset=0;
                    if(w.suspended) {
                        Worker::retain_signals(*w.suspended,w.spu);
                        w.spu=std::move(*w.suspended);
                        w.suspended.reset();
                        w.running=true;
                    }
                }
                if(!w.running && w.workload>=0) {
                    --group.workloads.at(w.workload).running;
                    w.workload=-1;
                    w.idle_grant=false;
                }
                active|=w.running;
            }
            if(redispatch || group.flag_receiver) dispatch(group);
        }
    }
};
}
