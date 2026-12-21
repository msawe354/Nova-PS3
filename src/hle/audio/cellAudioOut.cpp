#include "hle/HLEModule.hpp"
#include "audio/AudioSink.hpp"
#include <cstdlib>

namespace nova {
namespace {
constexpr uint32_t invalid=0x8002b242,unsupported=0x8002b245,mode=0x8002b246;
constexpr uint32_t primary=0,lpcm=0,stereo=2,fs48=4;

void availability(Ppu& p) {
    auto& r=p.gpr;
    if(r[3]!=primary) { r[3]=unsupported; return; }
    if(r[6] || !r[5] || r[5]>127 || (r[5]&(r[5]-1))) { r[3]=invalid;return; }
    r[3]=r[4]==lpcm && r[5]==fs48?stereo:0;
}
uint32_t configure(Ppu& p) {
    auto& r=p.gpr;
    if(r[3]!=primary) return unsupported;
    if(!r[4] || !p.pages.allows(r[4],16,MemoryManager::Read) || r[5] || r[6]>1) return invalid;
    unsigned param=p.load(r[4]),mix=p.load(r[4]+12);
    if((param>>24)!=stereo || ((param>>16)&255)!=lpcm) return mode;
    if(mix>2) return 0x8002b241;
    auto& a=p.sysutil.audio;
    a.downmix=mix;
    a.output_configured=true;
    return 0;
}
void get(Ppu& p) {
    auto& r=p.gpr;
    if(r[3]!=primary) {r[3]=unsupported;return;}
    if(!r[4] || !p.pages.allows(r[4],16,MemoryManager::Write) || r[5]) {r[3]=invalid;return;}
    p.store(r[4],stereo<<24);p.store(r[4]+4,0);p.store(r[4]+8,0);
    p.store(r[4]+12,p.sysutil.audio.downmix);
    r[3]=0;
}
}
HostCall audio_out_function(uint32_t id) {
    switch(id) {
    case 0xc01b4e7c:return availability;
    case 0x4692ab35:return [](Ppu& p){p.gpr[3]=configure(p);};
    case 0xed5d96af:return get;
    default:return nullptr;
    }
}
}
