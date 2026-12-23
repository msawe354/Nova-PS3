#include "kernel/synchronization/PrivateMutexes.hpp"
#include "memory/GuestSpan.hpp"
#include <algorithm>
#include <limits>

namespace nova {
namespace {
constexpr uint32_t again=0x80010001,invalid=0x80010002,unsupported=0x80010003,
    missing=0x80010005,deadlock=0x80010008,permission=0x80010009,busy=0x8001000a,
    timeout=0x8001000b,fault=0x8001000d,kresource=0x80010011;
constexpr uint32_t fifo=1,priority=2,inherit=3;
constexpr uint64_t forever=UINT64_MAX;
}
void PrivateMutexes::expire(Mutex& m,uint64_t now) {
    std::erase_if(m.queue,[&](uint32_t tid){
        auto& w=waits.at(tid);
        if(w.deadline==forever || w.deadline>now) return false;
        w.result=timeout;w.ready=true;
        return true;
    });
}
bool PrivateMutexes::blocked(ThreadState& t,uint64_t now,uint64_t& next_wake) {
    auto i=waits.find(t.id);
    if(i==waits.end()) return false;
    auto& w=i->second;
    if(!w.ready && w.deadline!=forever && w.deadline<=now) expire(objects.at(w.object),now);
    if(w.ready) {
        t.gpr[3]=w.result;waits.erase(i);
        return false;
    }
    if(w.deadline!=forever)
        next_wake=std::min(next_wake,now+std::min<uint64_t>(w.deadline-now,1000000));
    return true;
}
uint32_t PrivateMutexes::syscall(Ppu& p,uint32_t op) {
    const auto& r=p.gpr;
    if(op==100) {
        const auto out=r[3],attr=r[4];
        if((out&3) || (attr&3) || out>=0xe0000000 || attr>=0xe0000000 ||
            !GuestSpan<MemoryManager::Write>::valid(p,out,4) ||
            !GuestSpan<MemoryManager::Read>::valid(p,attr,40)) return fault;
        const auto protocol=p.load(attr),recursive=p.load(attr+4),shared=p.load(attr+8),adaptive=p.load(attr+12);
        if((protocol!=fifo && protocol!=priority && protocol!=inherit) ||
           (recursive!=0x10 && recursive!=0x20) || (shared!=0x100 && shared!=0x200) ||
           (adaptive!=0x1000 && adaptive!=0x2000)) return invalid;
        if(protocol==inherit || shared==0x100 || adaptive==0x1000) return unsupported;
        if(serial==UINT32_MAX || objects.size()>=8192) return again;
        const auto id=++serial;
        objects.emplace(id,Mutex{protocol,0,0,recursive==0x10,{}});
        p.store(out,id);
        return 0;
    }
    const auto i=objects.find(uint32_t(r[3]));
    if(r[3]>UINT32_MAX || i==objects.end()) return missing;
    auto& m=i->second;
    if(op==101) {
        if(m.owner) return busy;
        objects.erase(i);
        return 0;
    }
    if(op==102 || op==103) {
        if(!m.owner) {m.owner=p.id;return 0;}
        if(m.owner==p.id) {
            if(!m.recursive) return deadlock;
            if(m.recursions==UINT32_MAX) return kresource;
            ++m.recursions;return 0;
        }
        if(op==103) return busy;
        const auto now=thread_clock(),duration=r[4];
        // Zero means forever; a finite deadline that would wrap saturates instead.
        const auto until=duration?now+std::min(duration,(forever-1)-now):forever;
        waits.emplace(p.id,Wait{i->first,until});m.queue.push_back(p.id);
        p.threads.reschedule=true;
        return 0;
    }
    if(op!=104) return invalid;
    if(m.owner!=p.id) return permission;
    if(m.recursions) {--m.recursions;return 0;}
    expire(m,thread_clock());
    if(m.queue.empty()) {m.owner=0;return 0;}
    auto next=m.queue.begin();
    // First minimum preserves FIFO order for equal, live guest priorities.
    if(m.protocol==priority)
        next=std::min_element(m.queue.begin(),m.queue.end(),[&](uint32_t a,uint32_t b){
            return p.threads.other.at(a).priority<p.threads.other.at(b).priority;
        });
    m.owner=*next;waits.at(*next).ready=true;m.queue.erase(next);
    p.threads.reschedule=true; // ownership has already transferred: no stealing
    return 0;
}
}
