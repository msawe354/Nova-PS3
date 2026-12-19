#include "hle/HLEModule.hpp"

namespace nova {
namespace {
constexpr uint32_t failure=0x802100ff;
template<bool Fixed> void map_memory(Ppu& p) {
    auto& r=p.gpr;
    auto& map=p.sysutil.gcm;
    auto size=r[Fixed?5:4];
    if(!map.loaded || !p.pages.allows(r[3],size,MemoryManager::Read) ||
       (!Fixed && (!r[5] || !p.pages.allows(r[5],4,MemoryManager::Write)))) {
        r[3]=failure;
        return;
    }
    auto io=map.insert(r[3],size,Fixed?std::optional<uint64_t>(r[4]):std::nullopt);
    if(io && !Fixed) p.store(r[5],*io);
    r[3]=io?0:failure;
}
template<bool Reverse> void convert(Ppu& p) {
    auto value=p.sysutil.gcm.translate(p.gpr[3],Reverse);
    auto out=p.gpr[4];
    if(!value || !out || !p.pages.allows(out,4,MemoryManager::Write)) {
        p.gpr[3]=failure;
        return;
    }
    p.store(out,*value);
    p.gpr[3]=0;
}
}
HostCall gcm_function(uint32_t nid) {
    switch(nid) {
    case 0xa114ec67: return map_memory<false>;
    case 0x63441cb4: return map_memory<true>;
    case 0x21ac3697: return convert<false>;
    case 0x2a6fba9c: return convert<true>;
    case 0xdb23e867: return [](Ppu& p){ p.gpr[3]=p.sysutil.gcm.erase(p.gpr[3],true)?0:failure; };
    case 0xefd00f54: return [](Ppu& p){ p.gpr[3]=p.sysutil.gcm.erase(p.gpr[3],false)?0:failure; };
    default: return nullptr;
    }
}
}
