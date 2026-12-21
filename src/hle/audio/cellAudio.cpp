#include "hle/HLEModule.hpp"
#include "memory/GuestSpan.hpp"
#include <algorithm>
#include "audio/AudioSink.hpp"
#include <cmath>
#include <cstdlib>

namespace nova {
// Align the last due blocks of simultaneously running ports. A host stall
// longer than a full ring cannot be recovered, so limit catch-up to one ring.
void advance_audio(Ppu& p,uint64_t now) {
    auto& audio=p.sysutil.audio;
    unsigned due=0;
    for(auto& port:audio.ports) if(port.started && now>port.started) {
        auto total=(now-port.started)*3/16000;
        if(total>port.consumed) due=std::max(due,unsigned(std::min<uint64_t>(total-port.consumed,port.blocks)));
    }
    if(!due) return;
    std::array<std::array<float,512>,32> mix{};
    for(auto& port:p.sysutil.audio.ports) {
        if(!port.started || now<=port.started) continue;
        auto total=(now-port.started)*3/16000; // 48 kHz, 256 samples per block
        if(total<=port.consumed) continue;
        auto delta=total-port.consumed;
        auto block=port.bytes/port.blocks;
        unsigned count=unsigned(std::min<uint64_t>(delta,port.blocks));
        for(unsigned i=0;i<count;++i) {
            auto addr=port.base+128+block*((port.index+delta-count+i)%port.blocks);
            if(audio.sink) {
                auto& output=mix[due-count+i];
                for(unsigned frame=0;frame<256;frame++) {
                    auto read=[&](unsigned c) {
                        auto x=std::bit_cast<float>(p.load(addr+4*(port.channels*frame+c)));
                        return std::isfinite(x)?std::clamp(x,-1.f,1.f):0.f;
                    };
                    for(unsigned c=0;c<2;c++) {
                        float sample=read(c);
                        if(port.channels==8 && audio.downmix)
                            sample+=0.70710678f*(read(2)+read(4+c))+0.5f*read(6+c);
                        output[frame*2+c]+=port.level*sample;
                    }
                }
            }
            auto phys=p.translate(addr,block,MemoryManager::Write);
            std::fill_n(p.memory.data()+phys,block,0);
        }
        port.index=(port.index+delta)%port.blocks;
        p.store(port.base,0);p.store(port.base+4,port.index);
        port.consumed=total;
    }
    if(audio.sink) for(unsigned i=0;i<due;i++) {
        StereoBlock pcm;
        for(unsigned j=0;j<512;j++) pcm[j]=int16_t(std::lround(std::clamp(mix[i][j],-1.f,1.f)*32767));
        audio.sink->submit(pcm);
    }
}
void release_audio(Ppu& p) {
    auto& audio=p.sysutil.audio;
    for(auto& port:audio.ports) {
        if(port.base) p.pages.release(port.base);
        port={};
    }
    audio.initialized=false;
    audio.sink.reset();
}

namespace {
constexpr uint32_t already=0x80310701, failed=0x80310702, invalid=0x80310703,
                   full=0x80310704, unopened=0x80310706, inactive=0x80310708;

uint32_t open_port(Ppu& p) {
    const auto param=p.gpr[3],out=p.gpr[4];
    if(((param|out)&3) || !GuestSpan<MemoryManager::Read>::valid(p,param,28) ||
       !GuestSpan<MemoryManager::Write>::valid(p,out,4)) return invalid;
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
    if(id==0x89be28f2) {
        if(port.started) return 0x80310707;
        if(!a.sink && std::getenv("NOVA_AUDIO")) {
            try {a.sink=host_audio_sink();}
            catch(const std::runtime_error&) {return failed;}
        }
        port.started=thread_clock();
        port.consumed=0;
        return 0;
    }
    if(id==0x5b1e2c73) {
        if(!port.started) return 0x80310705;
        advance_audio(p,thread_clock());
        port.started=0;
        return 0;
    }
    if(id==0x4129fe2d) {
        if(!p.pages.release(port.base)) return failed;
        port={};
        return 0;
    }
    auto dst=p.gpr[4];
    if((dst&3) || !GuestSpan<MemoryManager::Write>::valid(p,dst,32)) return invalid;
    p.store(dst,port.base);
    p.store(dst+4,port.started?2:1);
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
    case 0x89be28f2: return call<0x89be28f2>;
    case 0x5b1e2c73: return call<0x5b1e2c73>;
    case 0x0b168f92: return call<0x0b168f92>;
    case 0xca5ac370: return call<0xca5ac370>;
    case 0xcd7bc431: return call<0xcd7bc431>;
    case 0x4129fe2d: return call<0x4129fe2d>;
    case 0x74a66af0: return call<0x74a66af0>;
    default: return nullptr;
    }
}
}
