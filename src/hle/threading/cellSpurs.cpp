#include "hle/HLEModule.hpp"
#include <algorithm>

namespace nova {
namespace {
// NOVA's private representation of the opaque 512-byte attribute object.
constexpr uint32_t invalid=0x80410702, alignment=0x80410710, null_pointer=0x80410711;
uint32_t attribute(Ppu& p,bool init) {
    auto& r=p.gpr;
    auto a=r[3];
    if(!a) return null_pointer;
    if(a&7) return alignment;
    p.pages.require(a,512,MemoryManager::Write);
    if(init) {
        // Internal ABI includes the revision and SDK before the public arguments.
        if(!r[6] || r[6]>6 || r[7]>255 || r[8]>3071 || r[9]>1) return invalid;
        std::fill_n(p.memory.data()+a,512,0);
        for(unsigned i=0;i<6;++i) p.store(a+4*i,uint32_t(r[4+i]));
    } else {
        if(r[5]>15) return invalid;
        if(!r[4] && r[5]) return null_pointer;
        p.pages.require(r[4],r[5],MemoryManager::Read);
        if(!p.load(a+8) || p.load(a+8)>6) return invalid;
        std::memmove(p.memory.data()+a+24,p.memory.data()+r[4],r[5]);
        std::fill(p.memory.data()+a+24+r[5],p.memory.data()+a+40,0);
        p.store(a+40,r[5]);
    }
    return 0;
}
}
HostCall spurs_function(uint32_t nid) {
    if(nid==0x95180230) return [](Ppu& p){p.gpr[3]=attribute(p,true);};
    if(nid==0x07529113) return [](Ppu& p){p.gpr[3]=attribute(p,false);};
    return nullptr;
}
}
