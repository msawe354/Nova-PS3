#include "hle/HLEModule.hpp"
#include "memory/GuestSpan.hpp"
#include "audio/AudioSink.hpp"
#include "audio/AudioTiming.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <cmath>
#include <cstdlib>

namespace nova {
namespace {
using StereoMix=std::array<float,512>;
uint64_t port_deadline(const AudioContext::Port& port) {
    return port.started+((port.consumed+1)*16000+2)/3;
}
void mix_block(StereoMix& out,const uint8_t* input,unsigned channels,bool surround,float gain) {
    for(unsigned frame=0;frame<256;++frame,input+=4*channels) {
        auto read=[input](unsigned channel) {
            uint32_t bits;
            std::memcpy(&bits,input+4*channel,4);
            if constexpr(std::endian::native==std::endian::little) bits=std::byteswap(bits);
            const auto sample=std::bit_cast<float>(bits);
            return std::isfinite(sample)?std::clamp(sample,-1.f,1.f):0.f;
        };
        if(surround) {
            const auto center=read(2);
            for(unsigned c=0;c<2;++c) {
                const auto sample=read(c)+0.70710678f*(center+read(4+c))+0.5f*read(6+c);
                out[frame*2+c]+=gain*sample;
            }
        } else {
            out[frame*2]+=gain*read(0);
            out[frame*2+1]+=gain*read(1);
        }
    }
}
}

uint64_t next_audio_block(const Ppu& p) {
    auto next=UINT64_MAX;
    if(p.sysutil.audio.initialized)
        for(const auto& port:p.sysutil.audio.ports)
            if(port.started) next=std::min(next,port_deadline(port));
    return next;
}

// Align the last due blocks of simultaneously running ports. A host stall
// longer than a full ring cannot be recovered, so limit catch-up to one ring.
void advance_audio(Ppu& p,uint64_t now) {
    auto& audio=p.sysutil.audio;
    struct Due {uint64_t total{},delta{};unsigned count{},bytes{};};
    std::array<Due,8> pending{};
    unsigned due=0;
    auto first_due=UINT64_MAX;
    for(unsigned i=0;i<audio.ports.size();++i) {
        const auto& port=audio.ports[i];
        if(!port.started || now<=port.started) continue;
        const auto total=(now-port.started)*3/16000; // 48 kHz, 256 samples per block
        if(total<=port.consumed) continue;
        first_due=std::min(first_due,port_deadline(port));
        const auto delta=total-port.consumed;
        auto count=unsigned(std::min<uint64_t>(delta,port.blocks));
        pending[i]={total,delta,count,port.bytes/port.blocks};
        due=std::max(due,count);
    }
    if(!due) return;

    const auto ring_addr=[](const AudioContext::Port& port,const Due& job,unsigned remaining) {
        return port.base+128+job.bytes*((port.index+job.delta-remaining)%port.blocks);
    };
    const auto clear_pcm=[&](uint64_t addr,unsigned bytes) {
        const auto dst=p.translate(addr,bytes,MemoryManager::Write);
        std::fill_n(p.memory.data()+dst,bytes,0);
    };
    if(!audio.sink) {
        // Drain each silent port contiguously and without allocating mixer scratch.
        for(unsigned i=0;i<audio.ports.size();++i) {
            const auto& port=audio.ports[i];
            const auto& job=pending[i];
            for(unsigned remaining=job.count;remaining;--remaining)
                clear_pcm(ring_addr(port,job,remaining),job.bytes);
        }
    } else {
        // Mix one stereo block at a time, newest due blocks aligned across ports.
        StereoMix mix;
        for(unsigned remaining=due;remaining;--remaining) {
            mix.fill(0.f);
            for(unsigned i=0;i<audio.ports.size();++i) {
                const auto& job=pending[i];
                if(job.count<remaining) continue;
                const auto& port=audio.ports[i];
                const auto addr=ring_addr(port,job,remaining);
                // Runtime-owned contiguous ring: check access once per block,
                // rather than once per PCM sample.
                const auto src=p.translate(addr,job.bytes,MemoryManager::Read);
                mix_block(mix,p.memory.data()+src,port.channels,port.channels==8 && audio.downmix,port.level);
                clear_pcm(addr,job.bytes);
            }
            StereoBlock pcm;
            for(unsigned j=0;j<pcm.size();++j) pcm[j]=int16_t(std::lround(std::clamp(mix[j],-1.f,1.f)*32767));
            audio.sink->submit(pcm);
        }
    }
    for(unsigned i=0;i<audio.ports.size();++i) {
        auto& port=audio.ports[i];
        const auto& job=pending[i];
        if(!job.count) continue;
        port.index=(port.index+job.delta)%port.blocks;
        p.store(port.base,0);p.store(port.base+4,port.index);
        port.consumed=job.total;
    }
    p.event_queues.notify_audio(first_due);
}
void release_audio(Ppu& p) {
    auto& audio=p.sysutil.audio;
    for(auto& port:audio.ports) {
        if(port.base) p.pages.release(port.base);
        port={};
    }
    audio.initialized=false;
    audio.sink.reset();
    p.event_queues.detach_audio();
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
    if(id==0xca5ac370) {
        if(a.sink && std::ranges::none_of(a.ports,[](const auto& port){return port.started!=0;}))
            a.sink->finish_stopped_output();
        release_audio(p); return 0;
    }
    if(id==0xcd7bc431) return open_port(p);
    if(id==0x04af134e) return p.event_queues.create_audio(p,p.gpr[3],p.gpr[4]);
    if(id==0x377e0cd9 || id==0xff3626fd)
        return p.event_queues.subscribe_audio(p,p.gpr[3],id==0x377e0cd9);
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
    case 0x04af134e: return call<0x04af134e>;
    case 0x377e0cd9: return call<0x377e0cd9>;
    case 0xff3626fd: return call<0xff3626fd>;
    default: return nullptr;
    }
}
}
