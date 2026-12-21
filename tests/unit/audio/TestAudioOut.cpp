#include "hle/HLEModule.hpp"
#include "audio/AudioSink.hpp"
namespace nova {void advance_audio(Ppu&,uint64_t);}
struct Capture final:nova::AudioSink {
    nova::StereoBlock block{};
    unsigned count{};
    void submit(const nova::StereoBlock& pcm) override {block=pcm;count++;}
};
int main() {
    nova::Ppu cpu(65536);
    auto& r=cpu.gpr;
    auto call=[&](uint32_t id,unsigned a,unsigned b,unsigned c,unsigned d) {
        r[3]=a;r[4]=b;r[5]=c;r[6]=d;
        nova::resolve_hle("cellSysutil",id)(cpu);
        return r[3];
    };
    constexpr unsigned query=0xc01b4e7c,config=0x4692ab35,get=0xed5d96af;
    if(call(query,0,0,4,0)!=2 || call(query,0,1,4,0) || call(query,0,0,1,0) ||
       !call(query,1,0,4,0) || !call(query,0,0,3,0)) return 1;
    cpu.store(128,2<<24);cpu.store(140,1);
    if(call(config,0,128,0,1) || call(get,0,256,0,0) || cpu.load(256)!=2<<24 || cpu.load(268)!=1) return 2;
    cpu.store(128,6<<24);
    if(!call(config,0,128,0,0) || !call(config,0,65532,0,0)) return 3;
    auto sink=std::make_shared<Capture>();
    auto& a=cpu.sysutil.audio;
    a.sink=sink;
    a.ports[0]={4096,2,2,4096,0.5f,100};
    a.ports[1]={16384,8,2,16384,1.f,100};
    cpu.store(4224,0x3f800000);cpu.store(4228,0xbf800000);
    cpu.store(16512,0x3f800000);cpu.store(16516,0x7fc00000);
    cpu.store(16512+32+8,0x3f800000);
    nova::advance_audio(cpu,5434);
    if(sink->count!=1 || sink->block[0]!=32767 || sink->block[1]!=-16384 ||
       sink->block[2]!=23170 || sink->block[3]!=23170 || cpu.load(4224) || cpu.load(16512)) return 4;
}
