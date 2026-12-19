#include "hle/HLEModule.hpp"
#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#endif
namespace nova {
namespace {
struct Pad { unsigned d1=0,d2=0,rx=128,ry=128,lx=128,ly=128; };
bool sample(unsigned port,Pad& out) {
#ifdef _WIN32
    XINPUT_STATE state{};
    if(port>=4 || XInputGetState(port,&state)!=ERROR_SUCCESS) return false;
    auto& g=state.Gamepad;
    unsigned b=g.wButtons;
    out.d1=((b>>5)&1)|((b>>5)&6)|((b>>1)&8)|((b&1)<<4)|((b&8)<<2)|((b&2)<<5)|((b&4)<<5);
    out.d2=(g.bLeftTrigger>30?1:0)|(g.bRightTrigger>30?2:0)|((b>>6)&12)|
           ((b&0x8000)>>11)|((b&0x2000)>>8)|((b&0x1000)>>6)|((b&0x4000)>>7);
    out.rx=(g.sThumbRX+32768)>>8; out.ry=(32767-g.sThumbRY)>>8;
    out.lx=(g.sThumbLX+32768)>>8; out.ly=(32767-g.sThumbLY)>>8;
    return true;
#else
    return false;
#endif
}
void info(Ppu& p) {
    auto ptr=p.gpr[3];
    if(!p.sysutil.ports) {p.gpr[3]=0x80121104;return;}
    p.pages.require(ptr,124,MemoryManager::Write);
    std::fill_n(p.memory.data()+ptr,124,0);
    unsigned connected=0;
    Pad pad;
    for(unsigned i=0;i<p.sysutil.ports;++i) if(sample(i,pad)) {
        p.store(ptr+12+4*i,1);
        p.store(ptr+68+4*i,1);
        ++connected;
    }
    p.store(ptr,p.sysutil.ports);
    p.store(ptr+4,connected);
    p.gpr[3]=0;
}
void data(Ppu& p) {
    auto port=p.gpr[3],dst=p.gpr[4];
    if(!p.sysutil.ports) {p.gpr[3]=0x80121104;return;}
    Pad pad;
    if(port>=p.sysutil.ports || !sample(port,pad)) {p.gpr[3]=0x80121107;return;}
    p.pages.require(dst,20,MemoryManager::Write);
    p.store(dst,8);
    p.store(dst+4,0x74);
    p.store(dst+8,(pad.d1<<16)|pad.d2);
    p.store(dst+12,(pad.rx<<16)|pad.ry);
    p.store(dst+16,(pad.lx<<16)|pad.ly);
    p.gpr[3]=0;
}
}
HostCall pad_function(uint32_t id) {
    if(id==0x1cf98800) return [](Ppu& p){
        if(p.sysutil.ports) {p.gpr[3]=0x80121103;return;}
        if(!p.gpr[3] || p.gpr[3]>7) {p.gpr[3]=0x80121102;return;}
        p.sysutil.ports=p.gpr[3]; p.gpr[3]=0;
    };
    if(id==0x4d9b75d5) return [](Ppu& p){
        p.gpr[3]=p.sysutil.ports?0:0x80121104;
        p.sysutil.ports=0;
    };
    if(id==0xa703a51d) return info;
    if(id==0x8b72cda1) return data;
    return nullptr;
}
}
