#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
namespace {
using Group=SpursScheduler::Group;
using Task=Group::Taskset::Task;
constexpr uint32_t invalid=0x80410902,busy=0x8041090a,state=0x8041090f,
                   alignment=0x80410910,nullptr_error=0x80410911;
constexpr unsigned ls_size=256*1024;

// ELF32, big endian, EM_SPU. Only file-backed executable bytes can be an entry.
bool load_task(Ppu& p,uint64_t elf,Task& task) {
    auto read=[&](uint64_t offset){return p.load(elf+offset);};
    if(elf>UINT32_MAX || read(0)!=0x7f454c46 || (read(4)>>8)!=0x010201 ||
       read(16)!=0x00020017 || read(20)!=1 || read(40)!=0x00340020)
        throw std::runtime_error("expected SPU ELF32 BE task at "+std::to_string(elf));
    task.entry=read(24);
    const uint64_t table=read(28);
    const auto count=read(44)>>16;
    if(count>128 || (task.entry&3) || elf+table+32*count>0x100000000ull)
        throw std::runtime_error("invalid SPU program table");
    task.image.resize(ls_size);
    bool executable=false;
    bool reserved=true;
    for(unsigned i=0;i<count;++i) {
        const uint64_t ph=table+32*i;
        if(read(ph)!=1) continue;
        auto offset=read(ph+4),local=read(ph+8),bytes=read(ph+16),mem=read(ph+20);
        if(bytes>mem || local>ls_size || mem>ls_size-local || elf+offset+bytes>0x100000000ull)
            throw std::runtime_error("invalid SPU task segment");
        if(!mem) continue;
        if(local<0x3000) reserved=false;
        std::fill_n(task.image.data()+local,mem,0);
        if(bytes) {
            auto src=p.translate(elf+offset,bytes,MemoryManager::Read);
            std::memcpy(task.image.data()+local,p.memory.data()+src,bytes);
        }
        if((read(ph+24)&1) && task.entry>=local && uint64_t(task.entry)+4<=local+bytes)
            executable=true;
    }
    if(!executable) throw std::runtime_error("SPU task entry outside executable image");
    return reserved;
}

uint32_t create(Ppu& p,Group& g,Group::Taskset& set,bool second) {
    auto& r=p.gpr;
    auto out=r[4],elf=r[5],args=second?r[6]:r[9];
    if(!out || !elf || !args) return nullptr_error;
    if(out%4 || elf%16) return alignment;
    if(set.shutdown || set.tasks.size()>=128) return busy;
    unsigned total=0;
    for(auto& [base,group]:p.sysutil.scheduler->groups)
        for(auto& [addr,ts]:group.tasksets) total+=ts.tasks.size();
    if(total>=256) return busy;
    Task task;
    if(second && r[7]) {
        if(r[7]%8 || p.load(r[7])!=0) return invalid;
        task.context=p.load(r[7]+8);
        task.context_size=p.load(r[7]+12);
    } else if(!second) {
        if(r[6]>UINT32_MAX || r[7]>ls_size) return invalid;
        task.context=r[6];
        task.context_size=r[7];
    }
    if(task.context_size) {
        if(!task.context || task.context_size>ls_size) return invalid;
        if(task.context&127) return alignment;
        p.translate(task.context,task.context_size,MemoryManager::Write);
    }
    p.translate(out,4,MemoryManager::Write);
    for(unsigned i=0;i<4;i++) task.args[i]=p.load(args+4*i);
    task.detached=!second;
    bool reserved=load_task(p,elf,task);
    // SPURS-managed programs reserve the first 12 KiB for the task runtime.
    // Place NOVA's current-task descriptor in the reserved area. A task with
    // no backing context cannot be saved by a blocking SPURS operation.
    if(reserved && task.context_size) {
        constexpr unsigned descriptor=0x2e00;
        auto put=[&](unsigned pos,uint32_t value) {
            for(unsigned j=0;j<4;j++) task.image[pos+j]=uint8_t(value>>(24-8*j));
        };
        put(0x1e8,0x544b0000); // task policy tag, big endian
        put(0x2fb8,descriptor);
        put(descriptor+0xc4,SpursScheduler::task_service_pc);
        put(descriptor+0x90,elf);
        put(descriptor+0x98,0);
        put(descriptor+0x9c,task.context);
        auto pattern=second?(r[7]?r[7]+16:0):r[8];
        if(pattern) {
            auto src=p.translate(pattern,16,MemoryManager::Read);
            std::memcpy(task.image.data()+descriptor+0xa0,p.memory.data()+src,16);
        }
        if(p.sysutil.scheduler->trace) std::fprintf(stderr,"SPURS context size=%x pattern=%x\n",
            task.context_size,unsigned(pattern));
    }
    unsigned id=0;
    while(set.tasks.contains(id)) ++id;
    set.tasks.emplace(id,std::move(task));
    p.store(out,id);
    p.sysutil.scheduler->dispatch(g);
    return 0;
}

uint32_t operation(Ppu& p,uint32_t id) {
    auto& r=p.gpr;
    if(id==0x8adadf65) {
        if(!r[3]) return nullptr_error;
        if(r[3]&7) return alignment;
        if(r[4]) return invalid;
        auto base=p.translate(r[3],32,MemoryManager::Write);
        std::fill_n(p.memory.data()+base,32,0);
        p.store(r[3]+4,r[5]);
        return 0;
    }
    if(!r[3]) return nullptr_error;
    if(!p.sysutil.scheduler || r[3]>UINT32_MAX) return state;
    for(auto& [base,g]:p.sysutil.scheduler->groups) {
        auto it=g.tasksets.find(r[3]);
        if(it==g.tasksets.end()) continue;
        auto& set=it->second;
        switch(id) {
        case 0x58d58fcf:
            if(!r[4]) return nullptr_error;
            p.store(r[4],base);
            return 0;
        case 0xbeb600ac:case 0xe14ca62d:
            return create(p,g,set,id==0xe14ca62d);
        case 0xa789e631:
            if(set.shutdown) return state;
            set.shutdown=true;
            return 0;
        case 0x9f72add3:
            if(!set.shutdown || set.joiner) return state;
            for(auto& [addr,q]:g.queues) if(q.taskset==r[3] && (q.attached || !q.waiters.empty())) return busy;
            for(auto& [addr,f]:g.events) if(f.taskset==r[3] && f.attached) return busy;
            if(!set.tasks.empty()) {
                set.joiner=p.id;
                p.threads.reschedule=true;
            } else {
                std::erase_if(g.events,[&](auto& e){return e.second.taskset==r[3];});
                std::erase_if(g.queues,[&](auto& q){return q.second.taskset==r[3];});
                g.tasksets.erase(it);
            }
            return 0;
        case 0x838fa4f0:case 0xa7a94892: {
            if(r[4]>=128 || !set.tasks.contains(r[4])) return invalid;
            auto& task=set.tasks.at(r[4]);
            if(task.detached || task.joiner) return state;
            if(r[5]) p.translate(r[5],4,MemoryManager::Write);
            if(task.state!=Task::State::Done) {
                if(id==0x838fa4f0) return busy;
                task.joiner=p.id;
                task.result=r[5];
                p.threads.reschedule=true;
            } else {
                if(r[5]) p.store(r[5],task.exit_code);
                set.tasks.erase(r[4]);
            }
            return 0;
        }
        }
    }
    return state;
}
template<uint32_t Id> void run(Ppu& p){p.gpr[3]=operation(p,Id);}
}

void SpursScheduler::task_service(Ppu& p,Group& g,Worker& worker) {
    auto& s=worker.spu;
    const auto service=s.reg[3][0];
    if(trace && !s.waiting) std::fprintf(stderr,"task service=%u worker=%u\n",service,worker.id);
    if(service==3) {
        // Cooperative poll. Only count pending work that this worker can
        // actually run. Idle grants are excluded.
        auto index=unsigned(&worker-g.workers.data());
        auto& set=g.tasksets.at(worker.taskset);
        using State=Group::Taskset::Task::State;
        uint32_t status=std::ranges::any_of(set.tasks,[](auto& item) {
            return item.second.state==State::Ready;
        })?1:0;
        for(auto& [id,job]:g.workloads) {
            if(job.ready && !job.shutdown && job.priority.at(index) && job.running<job.maximum)
                status|=2;
        }
        s.pc=s.reg[0][0]&0x3fffc;
        s.reg[3]={status,0,0,0};
        return;
    }
    if(service!=2) throw std::runtime_error("unsupported SPURS task service "+std::to_string(service));
    auto it=g.queues.find(s.mfc.ea);
    if(it==g.queues.end()) throw std::runtime_error("unbound SPURS task signal wait");
    auto& [addr,q]=*it;
    if((q.taskset && q.taskset!=worker.taskset) || (q.direction!=2 && q.direction!=3))
        throw std::runtime_error("unsupported SPURS queue wait direction");
    // Keep the task resident while the PPU produces a slot. Only resume
    // a guest pop when a committed item is visible beyond its cursor.
    auto get=p.load(addr+4)&65535,put=p.load(addr+8)>>16;
    if(get>=2*q.depth || put>=2*q.depth) throw std::runtime_error("invalid SPURS queue cursor");
    if(get==put) {
        if(!s.waiting && trace) std::fprintf(stderr,"task waiting on queue %x\n",addr);
        s.waiting=true;
        return;
    }
    if(trace) std::fprintf(stderr,"task queue ready %x get=%u put=%u\n",addr,get,put);
    s.waiting=false;
    s.pc=s.reg[0][0]&0x3fffc;
    s.reg[3]={};
}

void SpursScheduler::launch_tasks(Group& g) {
    for(auto& [addr,set]:g.tasksets) {
        unsigned running=std::ranges::count_if(g.workers,[&](auto& w){return w.taskset==addr;});
        for(auto& [id,task]:set.tasks) {
            if(running>=set.contention) break;
            if(task.state!=Task::State::Ready) continue;
            int best=-1;
            for(unsigned i=0;i<g.workers.size();++i)
                if(!g.workers[i].running && set.priorities[i] &&
                   (best<0 || set.priorities[i]>set.priorities[best])) best=i;
            if(best<0) {
                for(unsigned i=0;i<g.workers.size();i++) {
                    auto& w=g.workers[i];
                    if(!set.priorities[i] || !w.idle_grant || w.suspended || w.taskset || w.workload<0) continue;
                    if(best<0 || set.priorities[i]>set.priorities[best]) best=i;
                }
                if(best<0) break;
                auto& worker=g.workers[best];
                worker.suspended.emplace(std::move(worker.spu));
                worker.running=false;
            }
            auto& w=g.workers[best];
            Spu fresh;
            Worker::retain_signals(fresh,w.suspended?*w.suspended:w.spu);
            w.spu=std::move(fresh);
            w.spu.ls.swap(task.image);
            std::vector<uint8_t>().swap(task.image);
            w.spu.reg[1][0]=0x3fff0;
            w.spu.reg[3]=task.args;
            w.spu.reg[4]={uint32_t(set.argument>>32),uint32_t(set.argument),0,0};
            w.taskset=addr;
            w.task_id=id;
            task.state=Task::State::Running;
            if(trace) std::fprintf(stderr,"task start set=%08x id=%u worker=%u entry=%x\n",
                addr,id,w.id,task.entry);
            ++running;
            start(w,task.entry);
        }
    }
}
bool SpursScheduler::tasks_ready(Ppu& p,uint32_t thread) {
    if(!direct.empty() && !direct_ready(p,thread))return false;
    for(auto& [base,g]:groups) for(auto& [addr,set]:g.tasksets) {
        if(set.joiner==thread) {
            for(auto& [id,t]:set.tasks) if(t.state!=Task::State::Done || t.joiner) return false;
            std::erase_if(g.events,[&](auto& e){return e.second.taskset==addr;});
            std::erase_if(g.queues,[&](auto& q){return q.second.taskset==addr;});
            g.tasksets.erase(addr);
            return true;
        }
        for(auto& [id,t]:set.tasks) if(t.joiner==thread) {
            if(t.state!=Task::State::Done) return false;
            if(t.result) p.store(t.result,t.exit_code);
            set.tasks.erase(id);
            return true;
        }
    }
    return true;
}

HostCall task_execution_function(uint32_t id) {
    switch(id) {
    case 0x58d58fcf:return run<0x58d58fcf>;
    case 0xbeb600ac:return run<0xbeb600ac>;
    case 0xe14ca62d:return run<0xe14ca62d>;
    case 0x8adadf65:return run<0x8adadf65>;
    case 0xa789e631:return run<0xa789e631>;
    case 0x9f72add3:return run<0x9f72add3>;
    case 0x838fa4f0:return run<0x838fa4f0>;
    case 0xa7a94892:return run<0xa7a94892>;
    default:return nullptr;
    }
}
}
