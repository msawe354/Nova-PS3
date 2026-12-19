#include "hle/HLEModule.hpp"
#include <algorithm>

namespace nova {
namespace {
constexpr uint32_t inactive=0x80022902,invalid=0x80022904;
uint32_t perform(Ppu& p,unsigned op) {
    auto& t=p.sysutil.trophy;
    auto& r=p.gpr;
    if(!t.loaded) return inactive;
    if(op==0) {
        if(t.initialized) return 0x80022901;
        if(r[6] || (r[3]==0)!=(r[4]==0) ||
           !p.pages.allows(r[3],r[4],MemoryManager::Write)) return invalid;
        t.initialized=true;
        return 0;
    }
    if(!t.initialized) return inactive;
    if(op==1) {
        if(std::ranges::any_of(t.handles,[](auto id){return id!=0;})) return 0x80022913;
        t.initialized=false;
        return 0;
    }
    if(op==2) {
        if(!r[3] || !p.pages.allows(r[3],4,MemoryManager::Write)) return invalid;
        auto slot=std::ranges::find(t.handles,0u);
        if(slot==t.handles.end()) return 0x80022911;
        do { ++t.serial; } while(!t.serial || std::ranges::find(t.handles,t.serial)!=t.handles.end());
        *slot=t.serial;
        p.store(r[3],t.serial);
        return 0;
    }
    auto slot=std::ranges::find(t.handles,r[3]);
    if(!r[3] || slot==t.handles.end()) return 0x8002290d;
    *slot=0;
    return 0;
}
template<unsigned Op> void invoke(Ppu& p) {p.gpr[3]=perform(p,Op);}
}
HostCall trophy_function(uint32_t nid) {
    switch(nid) {
    case 0x39567781: return invoke<0>;
    case 0xa7fabf4d: return invoke<1>;
    case 0x1c25470d: return invoke<2>;
    case 0x623cd2dc: return invoke<3>;
    default: return nullptr;
    }
}
}
