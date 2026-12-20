#include "hle/HLEModule.hpp"
namespace nova {
namespace {
constexpr uint32_t invalid=0x8002b222,unsupported=0x8002b226;
// Packed pair of big endian halfwords, as returned by GetResolution.
uint32_t dimensions(uint64_t id) {
    switch(id) {
    case 1:return (1920u<<16)|1080;
    case 2:return (1280u<<16)|720;
    case 4:return (720u<<16)|480;
    case 5:return (720u<<16)|576;
    case 10:case 11:case 12:case 13:return ((1600u-160u*(id-10)-(id==13?160:0))<<16)|1080;
    default:return 0;
    }
}
bool available(uint64_t id,uint64_t aspect) {
    return dimensions(id) && aspect<=2 && (aspect!=1 || id==4 || id==5);
}
uint32_t configure(Ppu& p) {
    auto& r=p.gpr;
    if(r[3] || !r[4] || r[5] || r[6]>1) return invalid;
    auto cfg=p.load(r[4]);
    auto id=uint8_t(cfg>>24),format=uint8_t(cfg>>16),aspect=uint8_t(cfg>>8);
    if(!id) id=p.sysutil.display.resolution;
    if(!available(id,aspect) || format>2) return unsupported;
    auto pitch=p.load(r[4]+12);
    if(pitch<(dimensions(id)>>16)*(format==2?8u:4u) || (pitch&3)) return invalid;
    p.sysutil.display={id,format,uint8_t(aspect?aspect:2),pitch};
    return 0;
}
}
HostCall display_function(uint32_t nid) {
    switch(nid) {
    case 0xe558748d:return [](Ppu& p) {
        auto size=dimensions(p.gpr[3]);
        if(!size || !p.gpr[4]) {p.gpr[3]=invalid;return;}
        p.store(p.gpr[4],size);p.gpr[3]=0;
    };
    case 0xa322db75:return [](Ppu& p) {
        auto& r=p.gpr;
        r[3]=r[3] || r[5]>2 || r[6]?invalid:unsigned(available(r[4],r[5]));
    };
    case 0x0bae8772:return [](Ppu& p) {p.gpr[3]=configure(p);};
    case 0x887572d5:return [](Ppu& p) {
        auto out=p.gpr[5];
        if(p.gpr[3] || p.gpr[4] || !out) {p.gpr[3]=invalid;return;}
        auto d=p.sysutil.display;
        p.translate(out,16,MemoryManager::Write);
        p.store(out,0x01010000); // enabled, RGB
        p.store(out+4,0);
        p.store(out+8,(uint32_t(d.resolution)<<24)|0x10000|d.aspect);
        p.store(out+12,d.resolution==5?2:4);
        p.gpr[3]=0;
    };
    default:return nullptr;
    }
}
HostCall video_function(uint32_t nid) {
    if(nid==0x655a0364) return [](Ppu& p) {
        if(p.gpr[3] || !p.gpr[4]) {p.gpr[3]=0x8002b222;return;}
        p.store(p.gpr[4],std::bit_cast<uint32_t>(p.sysutil.gamma));
        p.gpr[3]=0;
    };
    if(nid==0x83a3ce59) return [](Ppu& p) {
        auto gamma=float(p.fpr[1]);
        if(p.gpr[3] || !(gamma>=0.8f && gamma<=1.2f)) {p.gpr[3]=0x8002b222;return;}
        p.sysutil.gamma=gamma;
        p.gpr[3]=0;
    };
    return nullptr;
}
}
