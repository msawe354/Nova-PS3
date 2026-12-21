#include "hle/HLEModule.hpp"
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#endif
namespace nova {
namespace {
constexpr uint32_t rumbling=1u<<31;
struct Pad { unsigned d1=0,d2=0,rx=128,ry=128,lx=128,ly=128,lt=0,rt=0; bool keyboard{}; };
bool sample(unsigned port,Pad& out) {
#ifdef _WIN32
    XINPUT_STATE state{};
    if(port>=4 || XInputGetState(port,&state)!=ERROR_SUCCESS) {
        auto use=std::getenv("NOVA_KEYBOARD");
        if(port || !use || std::string_view(use)!="1") return false;
        out={};out.keyboard=true;
        // Only the foreground Vulkan window receives game input.
        auto window=GetForegroundWindow();
        DWORD process{};
        if(!window || !GetWindowThreadProcessId(window,&process) || process!=GetCurrentProcessId()) return true;
        if(!GetPropW(window,L"NovaGuestInput")) return true;
        auto key=[](int k) {return (GetAsyncKeyState(k)&0x8000)!=0;};
        out.d1=key(VK_BACK)|(key('C')<<1)|(key('V')<<2)|(key(VK_RETURN)<<3)|
               (key(VK_UP)<<4)|(key(VK_RIGHT)<<5)|(key(VK_DOWN)<<6)|(key(VK_LEFT)<<7);
        out.d2=key('1')|(key('3')<<1)|(key('Q')<<2)|(key('E')<<3)|
               (key('I')<<4)|(key('L')<<5)|(key('K')<<6)|(key('J')<<7);
        out.lt=key('1')?255:0;out.rt=key('3')?255:0;
        auto axis=[&](int neg,int pos){return key(neg)==key(pos)?128:key(neg)?0:255;};
        out.lx=axis('A','D');out.ly=axis('W','S');
        out.rx=axis('F','H');out.ry=axis('T','G');
        return true;
    }
    auto& g=state.Gamepad;
    out.lt=g.bLeftTrigger;out.rt=g.bRightTrigger;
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
    auto phys=p.translate(ptr,124,MemoryManager::Write);
    std::fill_n(p.memory.data()+phys,124,0);
    unsigned connected=0;
    Pad pad;
    for(unsigned i=0;i<p.sysutil.ports;++i) if(sample(i,pad)) {
        p.store(ptr+12+4*i,1);
        p.store(ptr+40+4*i,p.sysutil.pad_settings[i]&2);
        p.store(ptr+68+4*i,pad.keyboard?0x03:0x13);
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
    bool pressure=p.sysutil.pad_settings[port]&2;
    auto pair=[](unsigned high,unsigned low){return (high<<16)|low;};
    auto buttons=[&](unsigned mask,unsigned a,unsigned b){return pair(mask&a?255:0,mask&b?255:0);};
    std::array<uint32_t,10> values{pressure?0x7au:0x74u,pair(pad.d1,pad.d2),
        pair(pad.rx,pad.ry),pair(pad.lx,pad.ly)};
    if(pressure) {
        values[4]=buttons(pad.d1,32,128);values[5]=buttons(pad.d1,16,64);
        values[6]=buttons(pad.d2,16,32);values[7]=buttons(pad.d2,64,128);
        values[8]=buttons(pad.d2,4,8);values[9]=pair(pad.lt,pad.rt);
    }
    if(!dst) {p.gpr[3]=0x80121102;return;}
    auto count=pressure?10u:4u;
    p.translate(dst,4+4*count,MemoryManager::Write);
    auto& previous=p.sysutil.pad_samples[port];
    if(previous==values) p.store(dst,0);
    else {
        p.store(dst,count*2);
        for(unsigned i=0;i<count;i++) p.store(dst+4+i*4,values[i]);
        previous=values;
    }
    p.gpr[3]=0;
}
template<unsigned Id> void configure(Ppu& p) {
    auto port=p.gpr[3],arg=p.gpr[4];
    if(!p.sysutil.ports) {p.gpr[3]=0x80121104;return;}
    if(port>=p.sysutil.ports || (Id==1 && arg!=0 && arg!=2) || (Id==2 && !arg)) {
        p.gpr[3]=0x80121102;return;
    }
    Pad pad;
    if(!sample(port,pad)) {p.gpr[3]=0x80121107;return;}
    auto& settings=p.sysutil.pad_settings[port];
    if constexpr(Id==1) settings=(settings&rumbling)|uint32_t(arg);
    if constexpr(Id==2) {
#ifdef _WIN32
        if(pad.keyboard) {p.gpr[3]=0x80121108;return;}
        auto ptr=p.translate(arg,2,MemoryManager::Read);
        auto small=p.memory[ptr],large=p.memory[ptr+1];
        if(small>1) {p.gpr[3]=0x80121102;return;}
        XINPUT_VIBRATION motors{WORD(large*257),WORD(small*65535)};
        if(XInputSetState(port,&motors)!=ERROR_SUCCESS) {p.gpr[3]=0x80121107;return;}
        settings=(settings&2)|((small || large)?rumbling:0);
#endif
    } else p.sysutil.pad_samples[port]={};
    p.gpr[3]=0;
}
}
void stop_motors(Ppu& p) {
#ifdef _WIN32
    XINPUT_VIBRATION off{};
    for(unsigned i=0;i<4;i++) if(p.sysutil.pad_settings[i]&rumbling) {
        XInputSetState(i,&off);
        p.sysutil.pad_settings[i]&=~rumbling;
    }
#endif
}
HostCall pad_function(uint32_t id) {
    if(id==0x0d5f2c14) return configure<0>;
    if(id==0x578e3c98) return configure<1>;
    if(id==0xf65544ee) return configure<2>;
    if(id==0x1cf98800) return [](Ppu& p){
        if(p.sysutil.ports) {p.gpr[3]=0x80121103;return;}
        if(!p.gpr[3] || p.gpr[3]>7) {p.gpr[3]=0x80121102;return;}
        p.sysutil.ports=p.gpr[3]; p.gpr[3]=0;
    };
    if(id==0x4d9b75d5) return [](Ppu& p){
        stop_motors(p);
        p.sysutil.pad_samples={};p.sysutil.pad_settings={};
        p.gpr[3]=p.sysutil.ports?0:0x80121104;
        p.sysutil.ports=0;
    };
    if(id==0xa703a51d) return info;
    if(id==0x8b72cda1) return data;
    return nullptr;
}
}
