#include "spu/SPU.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <bit>
#include <string>
#include <cstdlib>
#include <cstdio>
namespace nova {
namespace {
constexpr unsigned tag_event=1,list_event=2,queue_available_event=8;
constexpr unsigned queue_slots=16, global_barrier=0xc0;
bool tag_sync(unsigned cmd) {return cmd==0xc8 || cmd==0xcc;} // MFCEIEIO / MFCSYNC
bool signal_command(unsigned cmd) {return cmd>=0xa0 && cmd<=0xa2;}
unsigned free_queue_slots(const Spu::Mfc& mfc) {
    return queue_slots-std::min(queue_slots,unsigned(std::popcount(mfc.stalled_tags)+mfc.deferred.size()+mfc.barrier_queue.size()));
}
void publish_tag_status(Spu& spu) {
    auto& mfc=spu.mfc;
    if(!mfc.query) return;
    auto [mask,condition]=*mfc.query;
    auto pending=mfc.stalled_tags; // tag-local deferrals always have an active list
    for(auto& d:mfc.barrier_queue) pending|=1u<<d.tag;
    const auto ready=mask&~pending;
    if(condition==1 && !ready) return;
    if(condition==2 && ready!=mask) return;
    // Tg is the read-count 0->1 edge, not an interrupt for each overwrite.
    if(!mfc.status) spu.events|=tag_event;
    mfc.status=ready;
    mfc.query.reset();
}
void notify_list(Spu& spu,unsigned tag) {
    if(!spu.mfc.list_status) spu.events|=list_event;
    spu.mfc.list_status|=1u<<tag;
}
// Return true for a completed list, false for a stall. Reading each
// element at issue time allows the SPU to edit later entries before ACK.
bool transfer_list(Spu& spu,Ppu& p,Spu::Mfc::List& list) {
    while(list.next<list.end) {
        const auto flags=spu.word(list.next),ea=spu.word(list.next+4);
        if(flags&0x7fff8000u) throw std::runtime_error("invalid MFC list element flags");
        const auto n=flags&0x7fff;
        list.next+=8;
        if(n) {
            const auto lsa=n<16?(list.local&~15u)|(ea&15):list.local;
            if(list.get && list.next<list.end && lsa<list.end && uint64_t(lsa)+n>list.next)
                throw std::runtime_error("MFC list transfer overlaps future elements");
            spu.transfer(list.get?Spu::Dma::Get:Spu::Dma::Put,p,ea,lsa,n);
            list.local=(lsa+n+15)&~15u;
        }
        // Hardware ignores a stall bit on the last element.
        if((flags>>31) && list.next<list.end) return false;
    }
    return true;
}
// Start one captured data descriptor. The command registers are free for
// subsequent guest writes as soon as WrCmd accepts the descriptor.
void start_dma(Spu& spu,Ppu& p,const Spu::Mfc::Descriptor& d) {
    if(tag_sync(d.cmd)) return; // older operations are visible in our synchronous memory model
    if(signal_command(d.cmd)) {
        // PSL1GHT's managed SPE aperture is relative to the issuer's group,
        // never a process-global worker index. Only SNR1/SNR2 are writable.
        const auto offset=d.ea&0xfffff;
        if(d.ea<0xf0000000u || (offset!=0x5400c && offset!=0x5c00c))
            throw std::runtime_error("unsupported MFC signal target");
        spu.transfer(Spu::Dma::Put,p,d.ea,d.local,4);
        return;
    }
    if(d.cmd==0xb8) { // PUTQLLUC: 128 bytes, tag completion, no atomic-status response
        p.translate(d.ea,128,MemoryManager::Read);
        spu.transfer(Spu::Dma::Put,p,d.ea,d.local,128);
        spu.mfc.reservation.reset();
        return;
    }
    const bool get=d.cmd>=0x40;
    if(!(d.cmd&4)) {
        spu.transfer(get?Spu::Dma::Get:Spu::Dma::Put,p,d.ea,d.local,d.size);
        return;
    }
    Spu::Mfc::List list{d.ea,d.ea+d.size,d.local,get,bool(d.cmd&1)};
    if(!transfer_list(spu,p,list)) {
        spu.mfc.lists[d.tag]=list;
        spu.mfc.stalled_tags|=1u<<d.tag;
        notify_list(spu,d.tag);
    }
}
void run_tagged(Spu& spu,Ppu& p,const Spu::Mfc::Descriptor& d) {
    auto& mfc=spu.mfc;
    if(auto& active=mfc.lists[d.tag]) {
        // F orders its own command; B orders younger same-tag commands too.
        const bool ordered=tag_sync(d.cmd) || d.cmd==0xb8 || (d.cmd&3) || active->barrier ||
            std::ranges::any_of(mfc.deferred,[&](const auto& prev){return prev.tag==d.tag && ((prev.cmd&1) || tag_sync(prev.cmd));});
        if(ordered) {mfc.deferred.push_back(d);return;}
        if(d.cmd&4) throw std::runtime_error("unsupported unordered concurrent MFC lists with one tag");
    }
    start_dma(spu,p,d);
}
void submit(Spu& spu,Ppu& p,const Spu::Mfc::Descriptor& d) {
    auto& m=spu.mfc;
    if(!m.barrier_queue.empty() || (d.cmd==global_barrier && m.stalled_tags))
        m.barrier_queue.push_back(d);
    else if(d.cmd!=global_barrier) run_tagged(spu,p,d);
    // A barrier on an otherwise idle queue completes immediately.
}
void drain_barriers(Spu& spu,Ppu& p) {
    auto& m=spu.mfc;
    // No younger command can have started while the head barrier is blocked.
    // After retiring it, dispatch old-to-new until the next blocked barrier.
    while(!m.barrier_queue.empty()) {
        const auto d=m.barrier_queue.front();
        if(d.cmd==global_barrier) {
            if(m.stalled_tags) break;
        } else run_tagged(spu,p,d);
        m.barrier_queue.erase(m.barrier_queue.begin()); // at most 16 slots
    }
}
void resume_ordered(Spu& spu,Ppu& p,unsigned tag) {
    auto& queue=spu.mfc.deferred;
    for(auto it=queue.begin();it!=queue.end();) {
        if(it->tag!=tag) {++it;continue;}
        start_dma(spu,p,*it);
        it=queue.erase(it);
        if(spu.mfc.lists[tag]) break; // a new distinct stall requires its own ACK
    }
}
}
// Caller has already checked the source LS extent, transfer alignment and size.
void Spu::transfer_peer(Dma cmd,Ppu& cpu,U32 ea,U32 local,U32 size) {
    auto& scheduler=cpu.sysutil.scheduler;
    const auto index=(ea-0xf0000000u)>>20, offset=ea&0xfffffu;
    auto* worker=scheduler?scheduler->peer(*this,index):nullptr;
    if(!worker) throw std::out_of_range("unmapped MFC peer");
    auto& target=worker->spu;
    if(offset<target.ls.size() && size<=target.ls.size()-offset) {
        auto* local_bytes=ls.data()+local;
        auto* peer_bytes=target.ls.data()+offset;
        // The indexed worker may be the caller; avoid overlapping-copy UB.
        if(cmd==Dma::Get) std::memmove(local_bytes,peer_bytes,size);
        else std::memmove(peer_bytes,local_bytes,size);
    } else if(cmd==Dma::Put && size==4 && (offset==0x5400c || offset==0x5c00c)) {
        target.notify_signal(offset==0x5c00c,word(local));
    } else {
        throw std::out_of_range("invalid MFC peer LS or problem-state range");
    }
}
bool Spu::channel_op(Ppu* cpu,U32 code,U32 channel,Quad& data) {
    // Sample invalidated tickets before reads, explicit ACK, or reacquisition.
    // An external writer can store exactly the old bytes and still break a lock.
    observe_reservation_loss();
    if(decrementer_running && (channel==0 || (channel==8 && code==0xd)))
        sample_decrementer(read_ticks());
    if(code==0x10d) {
        auto value=data[0];
        switch(channel) {
        case 1: event_mask=value; return true;
        case 2:
            if((value&timer_event) && decrementer_running) {
                sample_decrementer(read_ticks());
                if(!(event_mask&timer_event)) decrementer_running=false;
            }
            events&=~value;
            return true;
        case 14: srr0=value&0x3fffc;return true;
        case 7: {
            const uint64_t now=read_ticks();
            sample_decrementer(now);
            if((~decrementer_value&value)>>31) events|=timer_event;
            decrementer_value=value;
            decrementer_sample=now;
            decrementer_running=true;
            return true;
        }
        case 16: mfc.local=value; return true;
        case 17: mfc.high=value; return true;
        case 18: mfc.ea=value; return true;
        case 19: mfc.size=value; return true;
        case 20:
            if(value>=32) throw std::runtime_error("invalid MFC tag");
            mfc.tag=value;
            return true;
        case 21: {
            const unsigned cmd=value&255;
            if(!cpu || (mfc.high && cmd!=global_barrier && !tag_sync(cmd))) throw std::runtime_error("unavailable MFC address space");
            if(!free_queue_slots(mfc)) return false;
            static const bool trace=std::getenv("NOVA_SPU_TRACE")!=nullptr;
            static thread_local unsigned records=0;
            if(trace && records<96) {
                std::fprintf(stderr,"DMA pc=%x cmd=%x ea=%x local=%x size=%x tag=%x\n",
                    pc,cmd,mfc.ea,mfc.local,mfc.size,mfc.tag);
                ++records;
            }
            if(cmd==global_barrier || tag_sync(cmd)) {
                submit(*this,*cpu,{cmd,mfc.tag,0,0,0});
                return true;
            }
            if(cmd==0xd0 || cmd==0xb4 || cmd==0xb0 || cmd==0xb8) {
                // Atomic storage commands always transfer a reservation line.
                if(((mfc.local|mfc.ea)&127) || mfc.local>ls.size()-128)
                    throw std::runtime_error("unaligned MFC atomic EA "+std::to_string(mfc.ea)+
                        " LSA "+std::to_string(mfc.local));
                if(cmd==0xb8) {
                    // Unlike the three immediate forms, the queued lock-line
                    // store has an implicit same-tag fence (CBEA 7.8.4).
                    Mfc::Descriptor d{cmd,mfc.tag,mfc.local,mfc.ea,128};
                    submit(*this,*cpu,d);
                    return true;
                }
                auto phys=cpu->translate(mfc.ea,128,MemoryManager::Read);
                if(cmd==0xd0) {
                    transfer(Dma::Get,*cpu,mfc.ea,mfc.local,128);
                    // Replacing a valid ticket is a local atomic-unit action,
                    // not a snoop from a writer (Cell BE Handbook 18.6.4).
                    mfc.reservation=cpu->reservations.reserve(phys,cpu->memory);
                    mfc.atomic_status=4;
                } else {
                    bool ok=cmd!=0xb4 || ReservationTable::matches(mfc.reservation,phys,cpu->memory);
                    if(ok) transfer(Dma::Put,*cpu,mfc.ea,mfc.local,128);
                    mfc.atomic_status=cmd==0xb4?U32(!ok):2u;
                    mfc.reservation.reset();
                }
                return true;
            }
            const bool list=(cmd>=0x24 && cmd<=0x26) || (cmd>=0x44 && cmd<=0x46);
            const bool direct=(cmd>=0x20 && cmd<=0x22) || (cmd>=0x40 && cmd<=0x42);
            const bool signal=signal_command(cmd);
            if(list || direct || signal) {
                if(signal && (mfc.size!=4 || ((mfc.ea^mfc.local)&15) ||
                   ((mfc.ea|mfc.local)&3) || uint64_t(mfc.local)+4>ls.size()))
                    throw std::runtime_error("invalid MFC signal transfer");
                if(list && ((mfc.ea&7) || (mfc.size&7) || mfc.size>16384 || mfc.ea>ls.size() ||
                   mfc.size>ls.size()-mfc.ea || mfc.local>=ls.size()))
                    throw std::runtime_error("invalid MFC list range");
                Mfc::Descriptor d{cmd,mfc.tag,mfc.local,mfc.ea,mfc.size};
                submit(*this,*cpu,d);
                return true;
            }
            throw std::runtime_error("unsupported MFC command "+std::to_string(cmd));
        }
        case 22: mfc.mask=value; return true;
        case 23:
            if(value>2) throw std::runtime_error("invalid MFC tag update");
            // The synchronous MFC accepts the request immediately even while
            // RdTagStat is occupied. IMMEDIATE replaces/cancels the old request;
            // multiple unpaired conditional requests have unspecified results.
            mfc.query=Mfc::Query{mfc.mask,value};
            publish_tag_status(*this);
            return true;
        case 26:
            if(value>=32) throw std::runtime_error("invalid MFC list acknowledgment");
            if(!mfc.lists[value]) return true;
            if(!cpu) throw std::runtime_error("unavailable MFC list address space");
            const bool was_full=!free_queue_slots(mfc);
            if(transfer_list(*this,*cpu,*mfc.lists[value])) {
                mfc.lists[value].reset();
                mfc.stalled_tags&=~(1u<<value);
                resume_ordered(*this,*cpu,value);
                drain_barriers(*this,*cpu);
                // A slot freed even if the next ordered list now stalls.
                if(was_full && free_queue_slots(mfc)) events|=queue_available_event;
                publish_tag_status(*this);
            } else notify_list(*this,value);
            return true;
        }
    } else if(code==0xd) {
        switch(channel) {
        case 0:
            if(!(events&event_mask)) return false;
            data={events&event_mask};return true;
        case 3: case 4: {
            auto& signal=signals.pending[channel-3];
            if(!signal) return false;
            data={*signal};signal.reset();return true;
        }
        case 8: data={decrementer_value};return true;
        case 11: data={event_mask};return true;
        case 12: data={mfc.mask};return true;
        case 13: data={U32(interrupts_enabled)};return true;
        case 15: data={srr0};return true;
        case 27:
            if(!mfc.atomic_status) return false;
            data={*mfc.atomic_status};mfc.atomic_status.reset();return true;
        case 25:
            if(!mfc.list_status) return false;
            data={mfc.list_status};mfc.list_status=0;return true;
        case 24:
            if(!mfc.status) return false;
            // RdTagStat drains the response channel, not the pending Tg
            // event. Only the separate WrEventAck clears that latch.
            data={*mfc.status};mfc.status.reset();
            return true;
        }
    } else if(code==0xf) {
        switch(channel) {
        case 0: data={U32((events&event_mask)!=0)};return true;
        case 3: case 4: data={U32(signals.pending[channel-3].has_value())};return true;
        case 7:case 8:case 11:case 12:case 13:case 14:case 15: data={1};return true;
        case 21: data={free_queue_slots(mfc)};return true;
        case 23: data={1};return true; // request accepted, independently of read channel 24
        case 24: data={U32(mfc.status.has_value())};return true;
        case 25: data={U32(mfc.list_status!=0)};return true;
        case 26: data={1};return true;
        case 27: data={U32(mfc.atomic_status.has_value())};return true;
        }
    }
    throw std::runtime_error("unsupported SPU channel "+std::to_string(channel));
}
}
