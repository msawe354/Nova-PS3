#include "hle/HLEModule.hpp"
#include "memory/GuestSpan.hpp"

namespace nova {
namespace {
// The no-flags 128-KiB PSL1GHT profile is implemented without opening a
// host network stack. This is a supported profile, not a claimed native
// minimum. Guest work memory remains caller-owned across finalization.
constexpr uint32_t supported_pool=128*1024;
constexpr uint64_t error=UINT64_MAX; // negative s32 for a rejected lifecycle operation
bool ordinary(uint64_t base,uint64_t bytes){
    return base && base<0xe0000000ull && bytes && bytes<=0xe0000000ull-base;
}
bool rw(Ppu& p,uint32_t ptr,uint32_t size) {
    return ordinary(ptr,size) && GuestSpan<MemoryManager::Read>::valid(p,ptr,size) &&
        GuestSpan<MemoryManager::Write>::valid(p,ptr,size);
}
void initialize(Ppu& p){
    auto& net=p.sysutil.net;const auto param=p.gpr[3];p.gpr[3]=error;
    if(!net.loaded || net.pool || !ordinary(param,12) || (param&3) ||
       !GuestSpan<MemoryManager::Read>::valid(p,param,12))return;
    const auto addr=p.load(param),bytes=p.load(param+4),flags=p.load(param+8);
    if(flags || (addr&3) || bytes<supported_pool || bytes>p.memory.size() || !rw(p,addr,bytes))return;
    net.pool=addr;net.bytes=bytes;p.gpr[3]=0;
}
void finalize(Ppu& p){
    auto& net=p.sysutil.net;
    if(!net.loaded || !net.pool){p.gpr[3]=error;return;}
    net.pool=net.bytes=0;net.owners.clear();
    p.gpr[3]=0;
}
template<unsigned offset> void error_location(Ppu& p){
    auto& net=p.sysutil.net;p.gpr[3]=0;
    if(!net.pool)return;
    auto& ids=net.owners;
    size_t i=0;
    for(;i<ids.size();++i)if(ids[i]==p.id)break;
    bool fresh=i==ids.size();
    if(fresh) {
        for(i=0;i<ids.size();++i){
            const auto t=p.threads.other.find(ids[i]);
            if(t==p.threads.other.end() || t->second.ended)break;
        }
        if(i>=net.bytes/8)return;
    }
    const uint32_t addr=net.pool+uint32_t(i*8);
    if(!rw(p,addr,8))return; // caller may have unmapped or protected the pool
    if(fresh) {
        if(i==ids.size())ids.push_back(p.id);else ids[i]=p.id;
        p.store(addr,0);p.store(addr+4,0);
    }
    p.gpr[3]=addr+offset;
}
}
HostCall offline_net_function(uint32_t nid){
    switch(nid){
    case 0x71f4c717: // netGetHostByName
    case 0xf7ac8941: // netGetHostByAddr
        return [](Ppu& p) {
            error_location<4>(p);
            if(p.gpr[3]) p.store(p.gpr[3],2); // TRY_AGAIN, resolver offline
            p.gpr[3]=0; // no hostent
        };
    case 0x139a9e9b:return initialize;
    case 0xb68d5625:return finalize;
    case 0x6005cde1:return error_location<0>;
    case 0xc9157d30:return error_location<4>;
    default:return nullptr; // no synthetic socket, DNS or connectivity successes
    }
}
}
