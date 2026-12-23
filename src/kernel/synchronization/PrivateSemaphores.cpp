#include "kernel/synchronization/PrivateSemaphores.hpp"
#include "memory/GuestSpan.hpp"
#include <algorithm>
#include <bit>
#include <limits>
namespace nova {
namespace {
constexpr uint32_t again=0x80010001,invalid=0x80010002,unimplemented=0x80010003,missing=0x80010005,
                   busy=0x8001000a,timeout=0x8001000b,fault=0x8001000d;
constexpr uint32_t fifo=1,priority=2,process_private=0x200;
constexpr auto forever=std::numeric_limits<uint64_t>::max();
int32_t s32(uint64_t v){return std::bit_cast<int32_t>(uint32_t(v));}
}
void PrivateSemaphores::expire(Object& sem,uint64_t now) {
    std::erase_if(sem.queue,[&](uint32_t tid) {
        auto& w=waits.at(tid);
        if(w.until==forever || now<w.until) return false;
        w.ready=true;w.result=timeout;return true;
    });
}
bool PrivateSemaphores::blocked(ThreadState& t,uint64_t now,uint64_t& next_wake) {
    auto it=waits.find(t.id);
    if(it==waits.end()) return false;
    auto& w=it->second;
    if(!w.ready && w.until!=forever && now>=w.until) expire(objects.at(w.object),now);
    if(w.ready) {
        t.gpr[3]=w.result;waits.erase(it);return false;
    }
    if(w.until!=forever)
        next_wake=std::min(next_wake,now+std::min<uint64_t>(w.until-now,1000000));
    return true;
}
uint32_t PrivateSemaphores::syscall(Ppu& p,uint32_t op) {
    auto& r=p.gpr;
    if(op==90) {
        const auto out=r[3],attr=r[4];
        if((out&3)||(attr&3)||out>=0xe0000000 || attr>=0xe0000000 ||
           !GuestSpan<MemoryManager::Write>::valid(p,out,4) ||
           !GuestSpan<MemoryManager::Read>::valid(p,attr,32)) return fault;
        const auto initial=s32(r[5]),maximum=s32(r[6]);
        const auto protocol=p.load(attr),sharing=p.load(attr+4);
        if(maximum<=0 || initial<0 || initial>maximum ||
           (protocol!=fifo && protocol!=priority)) return invalid;
        if(sharing==0x100) return unimplemented; // never alias a shared IPC object to a private one
        if(sharing!=process_private) return invalid;
        if(serial==UINT32_MAX || objects.size()>=8192) return again;
        auto id=++serial;
        objects.emplace(id,Object{uint32_t(initial),uint32_t(maximum),protocol,{}});
        p.store(out,id);return 0;
    }
    auto it=objects.find(uint32_t(r[3]));
    if(r[3]>UINT32_MAX || it==objects.end()) return missing;
    auto& sem=it->second;
    if(op==114) {
        auto out=r[4];
        if((out&3)||out>=0xe0000000 || !GuestSpan<MemoryManager::Write>::valid(p,out,4)) return fault;
        p.store(out,sem.available);return 0;
    }
    if(op==93 || op==92) {
        if(sem.available){--sem.available;return 0;}
        if(op==93) return busy;
        const auto now=thread_clock(),duration=r[4];
        if(duration && duration>=forever-now) return invalid;
        waits.emplace(p.id,Wait{it->first,duration?now+duration:forever});
        sem.queue.push_back(p.id);p.threads.reschedule=true;return 0;
    }
    const auto now=thread_clock();
    expire(sem,now); // a late post must not steal an expired waiter's timeout
    if(op==91) {
        if(!sem.queue.empty()) return busy;
        objects.erase(it);return 0;
    }
    const auto count=s32(r[4]);
    if(count<=0) return invalid;
    const auto wake=std::min<size_t>(sem.queue.size(),uint32_t(count));
    const auto remaining=uint32_t(count)-uint32_t(wake);
    if(remaining>sem.max-sem.available) return busy;
    if(!wake) {sem.available+=remaining;return 0;}
    if(sem.protocol==fifo) {
        for(size_t i=0;i<wake;++i) waits.at(sem.queue[i]).ready=true;
        sem.queue.erase(sem.queue.begin(),sem.queue.begin()+wake);
    } else {
        auto candidates=sem.queue;
        // Current guest priority, not a stale copy taken when waiting.
        std::stable_sort(candidates.begin(),candidates.end(),[&](uint32_t a,uint32_t b){
            return p.threads.other.at(a).priority<p.threads.other.at(b).priority;
        });
        for(size_t i=0;i<wake;++i) waits.at(candidates[i]).ready=true;
        std::erase_if(sem.queue,[&](uint32_t tid){return waits.at(tid).ready;});
    }
    sem.available+=remaining;
    p.threads.reschedule=true;
    return 0;
}
}
