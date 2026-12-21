#include "kernel/synchronization/EventQueues.hpp"
#include "audio/AudioTiming.hpp"
#include "memory/GuestSpan.hpp"

namespace nova {
namespace {
constexpr uint32_t invalid=0x80010002, missing=0x80010005,
                   busy=0x8001000a,timeout=0x8001000b,canceled=0x80010013;
constexpr uint32_t audio_invalid=0x80310703,audio_full=0x80310704;

void put64(Ppu& p,uint64_t address,uint64_t value) {
    p.store(address,uint32_t(value>>32));
    p.store(address+4,uint32_t(value));
}
void complete(ThreadState& thread,uint32_t error) {
    thread.queue_wait=0;
    thread.queue_until=0;
    thread.gpr[3]=error;
}
}

uint32_t EventQueues::create_audio(Ppu& p,uint64_t queue_out,uint64_t key_out) {
    if((queue_out&3) || (key_out&7) ||
       !GuestSpan<MemoryManager::Write>::valid(p,queue_out,4) ||
       !GuestSpan<MemoryManager::Write>::valid(p,key_out,8) ||
       (queue_out<key_out+8 && key_out<queue_out+4)) return audio_invalid;
    if(entries.size()>=64 || serial==UINT32_MAX) return audio_full;
    const auto id=++serial;
    const uint64_t key=(uint64_t(1)<<32)|id; // Nonzero local audio-queue namespace.
    entries.emplace(id,Queue{key,{},false});
    p.store(queue_out,id);
    put64(p,key_out,key);
    return 0;
}
uint32_t EventQueues::subscribe_audio(Ppu& p,uint64_t key,bool attach) {
    auto it=entries.find(uint32_t(key));
    if(it==entries.end() || it->second.key!=key || it->second.subscribed==attach)
        return audio_invalid;
    // A new subscriber must not inherit blocks completed before registration.
    if(attach) {advance_audio(p,thread_clock());++subscribers;}
    else --subscribers;
    it->second.ready_at.reset();
    it->second.subscribed=attach;
    return 0;
}
void EventQueues::detach_audio() {
    subscribers=0;
    for(auto& [id,queue]:entries) {queue.subscribed=false;queue.ready_at.reset();}
}
void EventQueues::notify_audio(uint64_t ready_at) {
    if(!subscribers) return;
    for(auto& [id,queue]:entries)
        if(queue.subscribed && !queue.ready_at) queue.ready_at=ready_at;
}
bool EventQueues::drives_audio(uint32_t id) const {
    const auto it=entries.find(id);
    return it!=entries.end() && it->second.subscribed;
}
bool EventQueues::waiting(ThreadState& thread,uint64_t now) {
    auto it=entries.find(thread.queue_wait);
    if(it==entries.end()) {complete(thread,canceled);return false;}
    auto& queue=it->second;
    if(queue.ready_at && *queue.ready_at<=now && *queue.ready_at<=thread.queue_until) {
        queue.ready_at.reset();
        // LV2 returns registers; the PSL1GHT wrapper stores the event data.
        // Audio wake-only events have no additional NOVA payload.
        thread.gpr[4]=queue.key;
        thread.gpr[5]=thread.gpr[6]=thread.gpr[7]=0;
        complete(thread,0);
        return false;
    }
    if(now>=thread.queue_until) {complete(thread,timeout);return false;}
    return true;
}
uint32_t EventQueues::syscall(Ppu& p,uint32_t op) {
    const auto id=p.gpr[3];
    if(id>UINT32_MAX) return missing;
    auto it=entries.find(uint32_t(id));
    if(it==entries.end()) return missing;
    if(op==129) {
        const auto mode=p.gpr[4];
        if(mode>1) return invalid;
        for(auto& [thread_id,thread]:p.threads.other) {
            if(thread.queue_wait!=id) continue;
            if(!mode) return busy;
            complete(thread,canceled);
            p.threads.reschedule=true;
        }
        if(it->second.subscribed) --subscribers;
        entries.erase(it);
        return 0;
    }
    if(op==133) {
        it->second.ready_at.reset();
        return 0;
    }
    const auto now=thread_clock(),duration=p.gpr[5];
    if(duration && duration>=UINT64_MAX-now) return invalid;
    p.queue_wait=uint32_t(id);
    p.queue_until=duration?now+duration:UINT64_MAX;
    if(!waiting(p,now)) return uint32_t(p.gpr[3]);
    p.threads.reschedule=true;
    return 0;
}
}
