#include "hle/HLEModule.hpp"
#include "scheduler/guest/SpursScheduler.hpp"

namespace nova {
namespace {
constexpr uint32_t invalid=0x80410802,missing=0x80410805,busy=0x8041080a;
std::string read_name(Ppu& p,uint64_t addr) {
    std::string name;
    if(!addr) return name;
    for(unsigned i=0;i<256;i++) {
        auto c=p.memory[p.translate(addr+i,1,MemoryManager::Read)];
        if(!c) return name;
        name.push_back(char(c));
    }
    throw std::runtime_error("unterminated workload name");
}
uint32_t set_name(Ppu& p) {
    auto& r=p.gpr;
    if(!r[3] || (r[3]&7) || r[4]>UINT32_MAX || r[5]>UINT32_MAX) return invalid;
    p.translate(r[3],48,MemoryManager::Write);
    if(p.load(r[3])!=1) return invalid;
    read_name(p,r[4]); read_name(p,r[5]);
    p.store(r[3]+40,r[4]); p.store(r[3]+44,r[5]);
    return 0;
}
uint32_t attribute(Ppu& p) {
    auto& r=p.gpr;
    auto addr=r[3],code=r[6],bytes=r[7],pri=r[9];
    if(!addr || (addr&7) || !code || (code&15) || !bytes || (bytes&15) ||
       bytes>0x3f600 || !pri || r[4]!=1 || r[1]>UINT32_MAX-120) return invalid;
    p.translate(code,bytes,MemoryManager::Read);
    auto src=p.translate(pri,8,MemoryManager::Read);
    auto dst=p.translate(addr,48,MemoryManager::Write);
    auto maximum=p.load(r[1]+116);
    if(!r[10] || r[10]>maximum || maximum>8) return invalid;
    std::array<uint8_t,8> priorities;
    std::copy_n(p.memory.data()+src,8,priorities.begin());
    if(std::ranges::any_of(priorities,[](auto v){return v>15;})) return invalid;
    p.store(addr,r[4]); p.store(addr+4,r[5]);
    p.store(addr+8,code); p.store(addr+12,bytes);
    p.store(addr+16,r[8]>>32); p.store(addr+20,r[8]);
    std::copy(priorities.begin(),priorities.end(),p.memory.data()+dst+24);
    p.store(addr+32,r[10]); p.store(addr+36,maximum);
    p.store(addr+40,0); p.store(addr+44,0);
    return 0;
}
uint32_t operate(Ppu& p,uint32_t nid) {
    auto& r=p.gpr;
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler || r[3]>UINT32_MAX || !scheduler->groups.contains(r[3])) return missing;
    auto& group=scheduler->groups.at(r[3]);
    if(nid==0xc0158d8b) {
        auto attr=r[5];
        if(!r[4] || !attr || (attr&7)) return invalid;
        p.translate(r[4],4,MemoryManager::Write);
        auto off=p.translate(attr,48,MemoryManager::Read);
        auto code=p.load(attr+8),bytes=p.load(attr+12);
        if(p.load(attr)!=1 || !code || (code&15) || !bytes || (bytes&15) || bytes>0x3f600) return invalid;
        auto base=p.translate(code,bytes,MemoryManager::Read);
        SpursScheduler::Group::Workload job;
        job.class_name=read_name(p,p.load(attr+40));
        job.instance_name=read_name(p,p.load(attr+44));
        job.data=(uint64_t(p.load(attr+16))<<32)|p.load(attr+20);
        job.minimum=p.load(attr+32); job.maximum=p.load(attr+36);
        std::copy_n(p.memory.data()+off+24,8,job.priority.begin());
        if(!job.minimum || job.minimum>job.maximum || job.maximum>8 ||
           std::ranges::any_of(job.priority,[](auto v){return v>15;})) return invalid;
        uint32_t id=0;
        while(group.workloads.contains(id)) ++id;
        if(id>=16) return busy;
        job.code.assign(p.memory.begin()+base,p.memory.begin()+base+bytes);
        group.workloads.emplace(id,std::move(job));
        p.store(r[4],id);
        return 0;
    }
    if(nid==0x7e4ea023) {scheduler->dispatch(group);return 0;}
    if(nid==0xc765b995) {
        if(!r[4]) return invalid;
        p.store(r[4],group.address+0x100);
        return 0;
    }
    if(r[4]>=16 || !group.workloads.contains(r[4])) return missing;
    auto& job=group.workloads.at(r[4]);
    switch(nid) {
    case 0x80a29e27: {
        if(!r[5] || job.shutdown) return invalid;
        auto src=p.translate(r[5],8,MemoryManager::Read);
        std::array<uint8_t,8> priorities;
        std::copy_n(p.memory.data()+src,8,priorities.begin());
        if(std::ranges::any_of(priorities,[](auto n){return n>15;})) return invalid;
        job.priority=priorities;
        scheduler->dispatch(group);
        return 0;
    }
    case 0xa73bf47e:
        if(r[5]>1) return invalid;
        if(r[5]) {
            if(group.flag_receiver) return busy;
            group.flag_receiver=uint32_t(r[4]);
        } else {
            if(group.flag_receiver!=r[4]) return missing;
            group.flag_receiver.reset();
        }
        p.store(group.address+0x100,UINT32_MAX);
        return 0;
    case 0x5fd43fe4:
        if(!job.shutdown) return invalid;
        if(job.running) {
            group.shutdown_waits[p.id]=r[4];
            p.threads.reschedule=true;
        }
        return 0;
    case 0xd2e23fa9:
        if(job.handler) return busy;
        if(!r[5] || r[5]>UINT32_MAX || r[6]>UINT32_MAX || r[5]%4) return invalid;
        p.translate(r[5],8,MemoryManager::Read);
        p.fetch(p.load(r[5]));
        job.handler=r[5];
        job.handler_arg=r[6];
        return 0;
    case 0x4c75deb8:
        if(!job.handler) return missing;
        job.handler=job.handler_arg=0;
        return 0;
    case 0x182d9890:
        if(job.shutdown || r[5]>8) return invalid;
        job.idle_request=r[5];
        scheduler->dispatch(group);
        return 0;
    case 0xf843818d:
        if(job.shutdown || r[5]>255) return invalid;
        job.ready=r[5];
        scheduler->dispatch(group);
        return 0;
    case 0x98d5b343: job.shutdown=true; job.ready=0; return 0;
    case 0x57e4dec3:
        if(!job.shutdown || job.running) return busy;
        for(auto& [tid,wid]:group.shutdown_waits) if(wid==r[4]) return busy;
        if(group.flag_receiver==r[4]) group.flag_receiver.reset();
        group.workloads.erase(r[4]);
        return 0;
    default: return invalid;
    }
}
// The scheduler serializes guest PPU imports and SPU dispatches. Preserve the
// pre-update count for the caller even if dispatch immediately consumes it.
template<uint32_t Op> void ready_count(Ppu& p) {
    auto& r=p.gpr;
    auto group=r[3],wid=r[4],out=r[5];
    if(!group || !out) {r[3]=0x80410811;return;}
    if(group&127) {r[3]=0x80410810;return;}
    if(wid>=16 || (Op!=0x75211196 && uint32_t(r[6])>255) ||
       (Op==0xf1d3552d && uint32_t(r[7])>255)) {r[3]=invalid;return;}
    auto& scheduler=p.sysutil.scheduler;
    if(!scheduler || group>UINT32_MAX || !scheduler->groups.contains(group)) {r[3]=missing;return;}
    auto& g=scheduler->groups.at(group);
    auto it=g.workloads.find(uint32_t(wid));
    if(it==g.workloads.end()) {r[3]=missing;return;}
    auto& job=it->second;
    if(job.shutdown) {r[3]=0x8041080f;return;}
    // Do not change the count or dispatch a worker if the old-value output
    // cannot be stored. This also rules out raw-SPU MMIO destinations.
    if(out>=0xe0000000ull) {r[3]=0x8041080d;return;}
    try { p.backing(out,4,MemoryManager::Write); }
    catch(const std::out_of_range&) {r[3]=0x8041080d;return;}
    const uint32_t old=job.ready;
    uint32_t next=old;
    if constexpr(Op==0x49a3426d) next=uint32_t(r[6]);
    if constexpr(Op==0xf1d3552d) {if(old==uint32_t(r[6])) next=uint32_t(r[7]);}
    if constexpr(Op==0x75211196) {
        // Public reference evaluates a signed 32-bit result before clamping
        // to the byte domain. Unsigned arithmetic avoids signed overflow.
        const int32_t sum=std::bit_cast<int32_t>(old+uint32_t(r[6]));
        next=uint32_t(std::clamp(sum,0,255));
    }
    p.store(out,old);
    if(next!=old) {job.ready=next;if(next) scheduler->dispatch(g);}
    r[3]=0;
}
template<uint32_t Id> void call(Ppu& p){p.gpr[3]=operate(p,Id);}
}
HostCall workload_function(uint32_t nid) {
    switch(nid) {
    case 0x49a3426d: return ready_count<0x49a3426d>;
    case 0x75211196: return ready_count<0x75211196>;
    case 0xf1d3552d: return ready_count<0xf1d3552d>;
    case 0x80a29e27: return call<0x80a29e27>;
    case 0x5fd43fe4: return call<0x5fd43fe4>;
    case 0xc765b995: return call<0xc765b995>;
    case 0xa73bf47e: return call<0xa73bf47e>;
    case 0xefeb2679: return [](Ppu& p){p.gpr[3]=attribute(p);};
    case 0x4a5eab63: return [](Ppu& p){p.gpr[3]=set_name(p);};
    case 0xc0158d8b: return call<0xc0158d8b>;
    case 0xd2e23fa9: return call<0xd2e23fa9>;
    case 0x4c75deb8: return call<0x4c75deb8>;
    case 0x182d9890: return call<0x182d9890>;
    case 0x7e4ea023: return call<0x7e4ea023>;
    case 0xf843818d: return call<0xf843818d>;
    case 0x98d5b343: return call<0x98d5b343>;
    case 0x57e4dec3: return call<0x57e4dec3>;
    default: return nullptr;
    }
}
}
