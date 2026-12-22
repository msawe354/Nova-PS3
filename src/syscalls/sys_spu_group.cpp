#include "kernel/LV2Kernel.hpp"
#include "memory/GuestBufferRange.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
namespace {
using Scheduler=SpursScheduler;
using Group=Scheduler::DirectGroup;
using State=Group::State;
using Thread=Scheduler::DirectThread;
using U=uint32_t;
using Addr=uint64_t;
constexpr U invalid=0x80010002,missing=0x80010005,busy=0x8001000a,
            fault=0x8001000d,bad_state=0x8001000f,resource=0x80010001;
constexpr unsigned ls_size=256*1024;

bool input(Ppu& p,Addr ptr,U size){return guest_buffer_range(p,ptr,size,MemoryManager::Read);}
bool output(Ppu& p,Addr ptr){return !(ptr&3) && guest_buffer_range(p,ptr,4,MemoryManager::Write);}
U name(Ppu& p,U addr,U size){
    if(size>128)return invalid;
    if(size && !input(p,addr,size))return fault;
    return 0;
}
U unpack(Ppu& p,Addr image,Thread& target) {
    if(!input(p,image,16))return fault;
    const auto kind=p.load(image),pc=p.load(image+4),table=p.load(image+8),n=p.load(image+12);
    if(kind || !n || n>256 || (pc&3) || pc>ls_size-4)return invalid;
    if(!input(p,table,16*n))return fault;
    target.initial_ls.resize(ls_size);bool has_entry=false;
    for(U i=0;i<n;i++){
        const Addr at=Addr(table)+16*i;
        const auto type=p.load(at),local=p.load(at+4),size=p.load(at+8),arg=p.load(at+12);
        if(type==4)continue; // informational only, never loads LS
        if(type!=1 && type!=2)return invalid;
        if(local>ls_size || size>ls_size-local)return invalid;
        if(!size)continue;
        auto* dst=target.initial_ls.data()+local;
        if(type==1){
            if(!input(p,arg,size))return fault;
            const auto off=p.translate(arg,size,MemoryManager::Read);
            std::copy_n(p.memory.data()+off,size,dst);
            has_entry|=pc>=local && Addr(pc)+4<=Addr(local)+size;
        }else for(U j=0;j<size;j++)dst[j]=uint8_t(arg>>(24-8*(j%4)));
    }
    target.entry=pc;
    return has_entry?0:invalid;
}
std::array<Addr,4> read_args(Ppu& p,Addr at){
    std::array<Addr,4> args;
    for(U i=0;i<4;i++)args[i]=(Addr(p.load(at+8*i))<<32)|p.load(at+8*i+4);
    return args;
}
U join_values(Ppu& p,Group& g){
    // Another PPU may have unmapped a result buffer while this one waited.
    // Recheck both before storing either result; permit a retry on EFAULT.
    if((g.cause_out && !output(p,g.cause_out)) || (g.status_out && !output(p,g.status_out))){
        g.joiner=0;g.cause_out=g.status_out=0;return fault;
    }
    if(g.cause_out)p.store(g.cause_out,g.cause);
    if(g.status_out)p.store(g.status_out,g.status);
    g.joiner=0;g.cause_out=g.status_out=0;g.state=State::joined;return 0;
}
}

uint32_t Lv2::spu_group_call(Ppu& p) {
    auto& s=p.sysutil.scheduler;const auto& r=p.gpr;
    if(r[11]==170){
        const Addr attr=r[6];
        if(!output(p,r[3]) || !input(p,attr,16))return fault;
        if(!r[4] || r[4]>6 || r[5]>255 || p.load(attr+8) || p.load(attr+12))return invalid;
        if(!spu_count || r[4]>spu_count)return resource;
        if(auto rc=name(p,p.load(attr+4),p.load(attr)))return rc;
        if(!s)s=std::make_shared<Scheduler>();
        if(s->direct.size()>=16 || p.sysutil.next_spu_id==UINT32_MAX)return resource;
        Group g;g.threads.resize(r[4]);const auto id=++p.sysutil.next_spu_id;
        s->direct.emplace(id,std::move(g));p.store(r[3],id);return 0;
    }
    if(!s)return missing;
    if(r[11]==165 || r[11]==166){
        for(auto& [id,g]:s->direct)for(auto& t:g.threads)if(t && t->worker.id==r[3]){
            if(r[11]==166){
                // Ordinary managed thread arguments are per-slot startup
                // state, not pointers kept alive or live SPU registers.
                if(g.state!=State::created && g.state!=State::joined)return bad_state;
                if(!input(p,r[4],32))return fault;
                t->args=read_args(p,r[4]);return 0;
            }
            if(!output(p,r[4]))return fault;
            if(!t->exit_status)return bad_state;
            p.store(r[4],*t->exit_status);return 0;
        }
        return missing;
    }
    const auto groupid=r[r[11]==172?4:3];
    if(groupid>UINT32_MAX)return missing;
    auto it=s->direct.find(U(groupid));if(it==s->direct.end())return missing;
    auto& g=it->second;
    switch(r[11]){
    case 172:{
        if(g.state!=State::created)return bad_state;
        if(r[5]>=g.threads.size())return invalid;
        auto& slot=g.threads[r[5]];if(slot)return busy;
        if(!output(p,r[3]) || !input(p,r[7],12) || !input(p,r[8],32))return fault;
        if(p.load(r[7]+8))return invalid; // ordinary, no special interrupt/TB options
        if(auto rc=name(p,p.load(r[7]),p.load(r[7]+4)))return rc;
        if(p.sysutil.next_spu_id==UINT32_MAX)return resource;
        Thread t;
        if(auto rc=unpack(p,r[6],t))return rc;
        t.args=read_args(p,r[8]);
        t.worker.id=++p.sysutil.next_spu_id;slot.emplace(std::move(t));p.store(r[3],slot->worker.id);return 0;
    }
    case 173:
        if(g.state!=State::created && g.state!=State::joined)return bad_state;
        if(std::ranges::any_of(g.threads,[](const auto& t){return !t;}))return bad_state;
        for(auto& t:g.threads){
            auto& w=t->worker;Spu fresh;fresh.ls=t->initial_ls;
            for(U i=0;i<4;i++)fresh.reg[3+i]={U(t->args[i]>>32),U(t->args[i]),0,0};
            fresh.signals.config=w.spu.signals.config;
            w.spu=std::move(fresh);t->exit_status.reset();s->start(w,t->entry);
        }
        g.state=State::running;g.cause=g.status=g.next_slot=0;return 0;
    case 174:
        if(g.state!=State::running)return bad_state;
        // A suspended group still owns its live LS, channels, PCs, and slots.
        // tick_direct runs only groups in State::running.
        g.state=State::suspended;return 0;
    case 175:
        if(g.state!=State::suspended)return bad_state;
        g.state=State::running;s->active=true;return 0;
    case 177:
        if(g.state!=State::running && g.state!=State::suspended)return bad_state;
        // External termination is a different join cause from an SPU's
        // thread/group exit. Do not invent individual mailbox exit values.
        for(auto& t:g.threads) {
            t->worker.running=false;
            t->worker.spu.stopped=true;
        }
        g.state=State::ended;g.cause=4;g.status=U(r[4]);
        if(g.joiner)p.threads.reschedule=true;
        return 0;
    case 178:
        if(g.joiner)return busy;
        if(g.state!=State::running && g.state!=State::suspended && g.state!=State::ended)return bad_state;
        if((r[4] && !output(p,r[4])) || (r[5] && !output(p,r[5])))return fault;
        g.cause_out=r[4];g.status_out=r[5];
        if(g.state==State::ended)return join_values(p,g);
        else{g.joiner=p.id;p.threads.reschedule=true;}
        return 0;
    case 171:
        if(g.joiner || g.state==State::running || g.state==State::suspended)return busy;
        s->direct.erase(it);
        if(s->direct.empty() && s->groups.empty())s.reset();
        return 0;
    default:return invalid;
    }
}

bool SpursScheduler::direct_ready(Ppu& p,U thread){
    for(auto& [id,g]:direct)if(g.joiner==thread){
        if(g.state!=State::ended)return false;
        if(U rc=join_values(p,g)){
            auto it=p.threads.other.find(thread);
            if(it!=p.threads.other.end())it->second.gpr[3]=rc;
            else if(p.id==thread)p.gpr[3]=rc;
        }
    }
    return true;
}
void SpursScheduler::tick_direct(Ppu* p,unsigned quantum){
    for(auto& [id,g]:direct){
        if(g.state!=State::running)continue;
        const auto slots=unsigned(g.threads.size());
        for(unsigned i=0;i<slots;++i){
            const unsigned slot=(g.next_slot+i)%slots;
            auto& t=*g.threads[slot];auto& w=t.worker;
            if(!w.running)continue;
            unsigned n=std::clamp(quantum,1u,32u);
            do{w.spu.step(p);}while(!w.spu.stopped && !w.spu.waiting && --n);
            if(!w.spu.stopped)continue;
            const U code=w.spu.stop_code;
            if(code==0x100){
                // The public spu_thread_group_yield STOP is a scheduling
                // request, not thread exit. The interpreter already advanced
                // the PC; preserve channels, LS and registers for resumption.
                w.spu.stopped=false;w.spu.stop_code=0;
                g.next_slot=(slot+1)%slots;
                break; // let other runnable groups take this scheduling pass
            }
            if((code!=0x101 && code!=0x102) || !w.spu.outbox)
                throw std::runtime_error("unsupported managed SPU stop/status "+std::to_string(code)+
                    " at PC "+std::to_string(w.spu.pc-4)+" (thread "+std::to_string(w.id)+")");
            const U status=*w.spu.outbox;w.spu.outbox.reset();w.running=false;
            if(code==0x102)t.exit_status=status;
            else {
                g.cause=1;g.status=status;
                for(auto& peer:g.threads){peer->worker.running=false;peer->worker.spu.stopped=true;}
                break;
            }
        }
        if(std::ranges::any_of(g.threads,[](auto& t){return t->worker.running;}))active=true;
        else{if(!g.cause)g.cause=2;g.state=State::ended;}
    }
}
}
