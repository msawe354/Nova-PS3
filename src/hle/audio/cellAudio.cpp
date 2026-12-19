#include "hle/HLEModule.hpp"
#include <algorithm>

namespace nova {
void release_audio(Ppu& p) {
    auto& audio=p.sysutil.audio;
    for(auto& port:audio.ports) {
        if(port.base) p.pages.release(port.base);
        port={};
    }
    audio.initialized=false;
}

namespace {
constexpr uint32_t already=0x80310701, failed=0x80310702, invalid=0x80310703,
                   full=0x80310704, unopened=0x80310706, inactive=0x80310708;

uint32_t open_port(Ppu& p) {
    const auto param=p.gpr[3],out=p.gpr[4];
    if(!param || !out || !p.pages.allows(param,28,MemoryManager::Read) ||
       !p.pages.allows(out,4,MemoryManager::Write)) return invalid;
    auto read64=[&](unsigned offset) {
        return (uint64_t(p.load(param+offset))<<32)|p.load(param+offset+4);
    };
    auto channels=read64(0),blocks=read64(8),attr=read64(16);
    if((channels!=2 && channels!=8) || (blocks!=8 && blocks!=16 && blocks!=32) ||
       (attr && attr!=0x1000)) return invalid;
    float gain=attr?std::bit_cast<float>(p.load(param+24)):1.f;
    if(!(gain>=0 && gain<=1)) return invalid;
    auto& ports=p.sysutil.audio.ports;
    for(unsigned i=0;i<ports.size();++i) {
        if(ports[i].base) continue;
        // Keep the BE read index and aligned PCM ring in a single allocation.
        auto bytes=uint32_t(channels*blocks*256*sizeof(float));
        auto size=(bytes+128+65535u)&~65535u;
        auto base=p.pages.allocate(size,65536);
        if(!base) return failed;
        std::fill_n(p.memory.data()+base,size,0);
        ports[i]={base,uint32_t(channels),uint32_t(blocks),bytes,gain};
        p.store(out,i);
        return 0;
    }
    return full;
}

uint32_t dispatch(Ppu& p,uint32_t id) {
    auto& a=p.sysutil.audio;
    if(!a.loaded) return inactive;
    if(id==0x0b168f92) {
        if(a.initialized) return already;
        a.initialized=true;
        return 0;
    }
    if(!a.initialized) return inactive;
    if(id==0xca5ac370) { release_audio(p); return 0; }
    if(id==0xcd7bc431) return open_port(p);
    if(p.gpr[3]>=a.ports.size()) return invalid;
    auto& port=a.ports[p.gpr[3]];
    if(!port.base) return unopened;
    if(id==0x4129fe2d) {
        if(!p.pages.release(port.base)) return failed;
        port={};
        return 0;
    }
    auto dst=p.gpr[4];
    if(!dst || !p.pages.allows(dst,32,MemoryManager::Write)) return invalid;
    p.store(dst,port.base);
    p.store(dst+4,1);
    p.store(dst+8,0); p.store(dst+12,port.channels);
    p.store(dst+16,0); p.store(dst+20,port.blocks);
    p.store(dst+24,port.bytes);
    p.store(dst+28,port.base+128);
    return 0;
}
template<uint32_t Id> void call(Ppu& p) { p.gpr[3]=dispatch(p,Id); }
}
HostCall audio_function(uint32_t nid) {
    switch(nid) {
    case 0x0b168f92: return call<0x0b168f92>;
    case 0xca5ac370: return call<0xca5ac370>;
    case 0xcd7bc431: return call<0xcd7bc431>;
    case 0x4129fe2d: return call<0x4129fe2d>;
    case 0x74a66af0: return call<0x74a66af0>;
    default: return nullptr;
    }
}
}
