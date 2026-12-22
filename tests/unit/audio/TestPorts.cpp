#include "hle/HLEModule.hpp"
#include "audio/AudioSink.hpp"
#include "kernel/LV2Kernel.hpp"
namespace nova {void advance_audio(Ppu&,uint64_t);}

int main() {
    nova::Ppu p(10*65536);
    p.pages.clear();
    p.pages.map(0,65536,6);
    auto call=[&](uint32_t id,uint64_t arg=0,uint64_t out=0) {
        auto fn=nova::resolve_hle("cellAudio",id);
        if(!fn) throw std::runtime_error("missing audio NID");
        p.gpr[3]=arg; p.gpr[4]=out;
        fn(p);
        return p.gpr[3];
    };
    constexpr auto init=0x0b168f92u,open=0xcd7bc431u,config=0x74a66af0u,close=0x4129fe2du;
    if(!call(init)) return 1;
    p.gpr[3]=0x11;
    nova::resolve_hle("cellSysmodule",0x32267a31)(p);
    if(p.gpr[3] || call(init) || !call(init)) return 2;
    auto free=p.pages.available();
    p.store(260,2); p.store(268,8);
    if(!call(open,256,65535) || p.pages.available()!=free) return 3;
    p.store(256,1);
    if(!call(open,256,128)) return 4;
    p.store(256,0);
    for(unsigned i=0;i<8;i++)
        if(call(open,256,128) || p.load(128)!=i) return 5;
    if(!call(open,256,128) || call(config,0,512)) return 6;
    auto base=p.load(512),pcm=p.load(540);
    if(p.load(base) || p.load(516)!=1 || p.load(524)!=2 || p.load(532)!=8 ||
       p.load(536)!=16384 || pcm!=base+128) return 7;
    p.store(pcm,123);
    p.gpr[11]=349;
    p.gpr[3]=base;
    nova::Lv2{}.dispatch(p);
    if(p.gpr[3]!=0x80010002 || p.load(pcm)!=123 || p.pages.available()!=65536) return 14;
    constexpr unsigned start=0x89be28f2,stop=0x5b1e2c73;
    if(!call(stop) || call(start) || !call(start) || call(config,0,512) || p.load(516)!=2) return 15;
    auto now=p.sysutil.audio.ports[0].started;
    nova::advance_audio(p,now+5333);
    if(p.load(base+4) || p.load(pcm)!=123) return 16;
    nova::advance_audio(p,now+5334);
    if(p.load(base+4)!=1 || p.load(pcm)) return 17;
    nova::advance_audio(p,now+48000);
    if(p.load(base+4)!=1 || call(stop) || !call(stop)) return 18;
    if(call(close) || !call(close) || !call(config,0,512)) return 8;
    if(call(open,256,128) || call(config,0,512) || p.load(p.load(540))) return 9;
    struct FinishProbe final : nova::AudioSink {
        unsigned finishes{};
        void submit(const nova::StereoBlock&) override {}
        void finish_stopped_output() override {++finishes;}
    };
    const auto sink=std::make_shared<FinishProbe>();p.sysutil.audio.sink=sink;
    if(call(0xca5ac370) || p.pages.available()!=free || sink->finishes!=1) return 10;
    // An explicit quit with a still-playing port is an abort, not a drain.
    if(call(init) || call(open,256,128)) return 19;
    p.sysutil.audio.sink=sink;
    if(call(start) || call(0xca5ac370) || sink->finishes!=1 || p.pages.available()!=free) return 20;
    if(call(init)) return 11;
    p.store(260,8); p.store(268,32);
    if(call(open,256,128) || !call(open,256,128)) return 12;
    p.sysutil.audio.sink=sink;
    p.gpr[3]=0x11;
    nova::resolve_hle("cellSysmodule",0x112a5ee9)(p);
    if(p.gpr[3] || p.pages.available()!=free || !call(init) || sink->finishes!=1) return 13;
}
