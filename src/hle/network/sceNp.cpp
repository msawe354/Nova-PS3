#include "hle/HLEModule.hpp"
#include "memory/GuestSpan.hpp"
namespace nova {
namespace {
constexpr uint32_t already=0x8002aa01,inactive=0x8002aa02,invalid=0x8002aa03;
void init(Ppu& p) {
    auto& np=p.sysutil.np;
    auto bytes=p.gpr[3],pool=p.gpr[4];
    if(!np.loaded) p.gpr[3]=inactive;
    else if(np.pool) p.gpr[3]=already;
    else if(!GuestSpan<MemoryManager::Write>::valid(p,pool,bytes)) p.gpr[3]=invalid;
    else {
        np.pool=pool;
        np.bytes=bytes;
        p.gpr[3]=0;
    }
}
void status(Ppu& p) {
    auto addr=p.gpr[3];
    if(!p.sysutil.np.pool) p.gpr[3]=inactive;
    else if((addr&3) || !GuestSpan<MemoryManager::Write>::valid(p,addr,4)) p.gpr[3]=invalid;
    else {
        p.store(addr,UINT32_MAX); // Offline, no PSN session
        p.gpr[3]=0;
    }
}
}
HostCall np_function(uint32_t nid) {
    if(nid==0xbd28fdbf) return init;
    if(nid==0xa7bff757) return status;
    if(nid==0x4885aa18) return [](Ppu& p){
        auto& np=p.sysutil.np;
        p.gpr[3]=np.pool?0:inactive;
        np.pool=np.bytes=0;
    };
    return nullptr;
}
}
