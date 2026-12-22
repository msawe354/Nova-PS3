#include "hle/HLEModule.hpp"
#include "hle/input/PadInput.hpp"
#include "memory/GuestSpan.hpp"
#include <algorithm>
#include <utility>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#endif
namespace nova {
#ifdef NOVA_HAS_SDL_GAMEPAD
bool sample_sdl_pad(Ppu&,unsigned,PadSample&);
#endif
uint8_t pad_axis(int16_t value,bool inverted) {
    return uint8_t(std::min(255,(32768+(inverted?-int(value):int(value)))>>8));
}
void set_pad_sampler(Ppu& p,PadSampler provider) {
    p.sysutil.sdl_pads.reset();
    p.sysutil.pad_sampler=std::move(provider);
    p.sysutil.pad_connections={};
    p.sysutil.pad_samples={};
}
namespace {
constexpr uint32_t rumbling=1u<<31;
constexpr uint32_t invalid=0x80121102,not_initialized=0x80121104,no_device=0x80121107;
bool sample_host(Ppu& p,unsigned port,PadSample& out) {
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
    out.actuator=true;
    out.lt=g.bLeftTrigger;out.rt=g.bRightTrigger;
    unsigned b=g.wButtons;
    out.d1=((b>>5)&1)|((b>>5)&6)|((b>>1)&8)|((b&1)<<4)|((b&8)<<2)|((b&2)<<5)|((b&4)<<5);
    out.d2=(g.bLeftTrigger>30?1:0)|(g.bRightTrigger>30?2:0)|((b>>6)&12)|
           ((b&0x8000)>>11)|((b&0x2000)>>8)|((b&0x1000)>>6)|((b&0x4000)>>7);
    static const auto deadzone=xinput_deadzone(std::getenv("NOVA_PAD_DEADZONE"));
    xinput_sticks(out,g.sThumbLX,g.sThumbLY,g.sThumbRX,g.sThumbRY,deadzone);
    return true;
#elif defined(NOVA_HAS_SDL_GAMEPAD)
    return sample_sdl_pad(p,port,out);
#else
    return false;
#endif
}
bool sample(Ppu& p,unsigned port,PadSample& out) {
    const auto& input=p.sysutil.pad_sampler;
    const auto connected=input?input(port,out):sample_host(p,port,out);
    auto& state=p.sysutil.pad_connections[port];
    if(connected!=state.connected || (connected && (out.keyboard!=state.keyboard || out.source_id!=state.source_id))) {
        state={connected,out.keyboard,true,out.source_id};
        p.sysutil.pad_samples[port]={};
    }
    return connected;
}
std::optional<uint64_t> output(Ppu& p,uint64_t ptr,unsigned size) {
    if(!ptr || (ptr&3)) return {};
    try {
        auto phys=p.translate(ptr,size,MemoryManager::Write);
        if(phys>p.memory.size() || size>p.memory.size()-phys) return {};
        return phys;
    } catch(const std::out_of_range&) {return {};}
}
unsigned capabilities(const PadSample& pad) {
    return 0x03|(pad.actuator?0x10:0);
}
// PSL1GHT padInfo (NOT padInfo2): two 127-entry big-endian ID tables,
// byte statuses, then one byte of ABI tail padding.
void legacy_info(Ppu& p) {
    constexpr size_t slots=127,vendor=12,product=vendor+2*slots,status=product+2*slots;
    constexpr size_t bytes=(status+slots+3)&~size_t(3);
    static_assert(bytes==648);
    if(!p.sysutil.ports) {p.gpr[3]=not_initialized;return;}
    auto dst=p.gpr[3];
    if(!dst || (dst&3)) {p.gpr[3]=invalid;return;}
    try {
        GuestSpan<MemoryManager::Write> output(p,dst,bytes); // validate before polling
        std::array<uint8_t,bytes> report{};
        auto be16=[&](size_t off,uint16_t value){report[off]=uint8_t(value>>8);report[off+1]=uint8_t(value);};
        unsigned connected=0;
        for(unsigned i=0;i<p.sysutil.ports;++i) {
            PadSample pad;
            if(!sample(p,i,pad)) continue;
            ++connected;
            be16(vendor+i*2,pad.vendor);be16(product+i*2,pad.product);
            report[status+i]=1; // connected only; no Info2 assignment-change latch
        }
        // Counts are <=7 but fields are 32-bit big-endian.
        report[3]=uint8_t(p.sysutil.ports);report[7]=uint8_t(connected);
        size_t at=0;output.write(p,[&](auto part){
            std::copy_n(report.data()+at,part.size(),part.data());at+=part.size();return true;
        });
        p.gpr[3]=0;
    } catch(const std::out_of_range&) {p.gpr[3]=invalid;}
}
void info(Ppu& p) {
    auto ptr=p.gpr[3];
    if(!p.sysutil.ports) {p.gpr[3]=0x80121104;return;}
    auto phys=output(p,ptr,124);
    if(!phys) {p.gpr[3]=invalid;return;}
    std::fill_n(p.memory.data()+*phys,124,0);
    unsigned connected=0;
    for(unsigned i=0;i<p.sysutil.ports;++i) {
        PadSample pad;
        const bool present=sample(p,i,pad);
        auto& state=p.sysutil.pad_connections[i];
        p.store(ptr+12+4*i,unsigned(present)|(state.changed?2u:0u));
        state.changed=false;
        if(present) {
            p.store(ptr+40+4*i,p.sysutil.pad_settings[i]&2);
            p.store(ptr+68+4*i,capabilities(pad));
            ++connected;
        }
    }
    p.store(ptr,p.sysutil.ports);
    p.store(ptr+4,connected);
    p.gpr[3]=0;
}
void capability(Ppu& p) {
    const auto port=p.gpr[3],dst=p.gpr[4];
    if(!p.sysutil.ports) {p.gpr[3]=not_initialized;return;}
    if(port>=p.sysutil.ports) {p.gpr[3]=invalid;return;}
    PadSample pad;
    if(!sample(p,port,pad)) {p.gpr[3]=no_device;return;}
    auto address=output(p,dst,128);
    if(!address) {p.gpr[3]=invalid;return;}
    std::fill_n(p.memory.data()+*address,128,0);
    p.store(dst,capabilities(pad));
    p.gpr[3]=0;
}
void data(Ppu& p) {
    auto port=p.gpr[3],dst=p.gpr[4];
    if(!p.sysutil.ports) {p.gpr[3]=not_initialized;return;}
    PadSample pad;
    if(port>=p.sysutil.ports || !sample(p,port,pad)) {p.gpr[3]=no_device;return;}
    const bool pressure=(p.sysutil.pad_settings[port]&2)!=0;
    auto pair=[](unsigned high,unsigned low){return (high<<16)|low;};
    auto buttons=[&](unsigned mask,unsigned a,unsigned b){return pair(mask&a?255:0,mask&b?255:0);};
    std::array<uint32_t,10> values{pressure?0x7au:0x74u,pair(pad.d1,pad.d2),
        pair(pad.rx,pad.ry),pair(pad.lx,pad.ly)};
    if(pressure) {
        values[4]=buttons(pad.d1,32,128);values[5]=buttons(pad.d1,16,64);
        values[6]=buttons(pad.d2,16,32);values[7]=buttons(pad.d2,64,128);
        values[8]=buttons(pad.d2,4,8);values[9]=pair(pad.lt,pad.rt);
    }
    auto count=pressure?10u:4u;
    if(!output(p,dst,4+4*count)) {p.gpr[3]=invalid;return;}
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
    if(port>=p.sysutil.ports || (Id==1 && arg!=0 && arg!=2) || (Id==2 && !arg) || (Id==3 && arg>1)) {
        p.gpr[3]=0x80121102;return;
    }
    PadSample pad;
    if(!sample(p,port,pad)) {p.gpr[3]=no_device;return;}
    auto& settings=p.sysutil.pad_settings[port];
    if constexpr(Id==1 || Id==3) {
        const auto next=(settings&rumbling)|uint32_t(Id==3?arg*2:arg);
        // Do not turn repeated guest configuration into a new input sample.
        if(settings!=next) p.sysutil.pad_samples[port]={};
        settings=next;
    } else if constexpr(Id==2) {
        if(!pad.actuator || p.sysutil.pad_sampler) {p.gpr[3]=0x80121108;return;}
#ifdef _WIN32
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
    if(id==0xf83f8182) return configure<3>;
    if(id==0xf65544ee) return configure<2>;
    if(id==0x1cf98800) return [](Ppu& p){
        if(p.sysutil.ports) {p.gpr[3]=0x80121103;return;}
        if(!p.gpr[3] || p.gpr[3]>7) {p.gpr[3]=0x80121102;return;}
        p.sysutil.ports=p.gpr[3]; p.gpr[3]=0;
    };
    if(id==0x4d9b75d5) return [](Ppu& p){
        stop_motors(p);
        p.sysutil.sdl_pads.reset();
        p.sysutil.pad_samples={};p.sysutil.pad_settings={};p.sysutil.pad_connections={};
        p.gpr[3]=p.sysutil.ports?0:0x80121104;
        p.sysutil.ports=0;
    };
    if(id==0x3aaad464) return legacy_info;
    if(id==0xa703a51d) return info;
    if(id==0xdbf4c59c) return capability;
    if(id==0x8b72cda1) return data;
    return nullptr;
}
}
