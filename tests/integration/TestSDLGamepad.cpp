#include "core/Emulator.hpp"
#include <SDL.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
struct Session {
    Session() {check(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)==0,"init test controller subsystem");}
    ~Session() {SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);}
};
struct Virtual {
    int dev=-1;
    SDL_Joystick* joy{};
    Virtual() {
#if SDL_VERSION_ATLEAST(2,24,0)
        SDL_VirtualJoystickDesc desc{};desc.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type=SDL_JOYSTICK_TYPE_GAMECONTROLLER;desc.naxes=SDL_CONTROLLER_AXIS_MAX;
        desc.nbuttons=SDL_CONTROLLER_BUTTON_MAX;desc.vendor_id=0x1234;desc.product_id=0x4321;
        dev=SDL_JoystickAttachVirtualEx(&desc);
#else
        dev=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,SDL_CONTROLLER_AXIS_MAX,SDL_CONTROLLER_BUTTON_MAX,0);
#endif
        check(dev>=0 && SDL_IsGameController(dev),"create mapped virtual controller");
        joy=SDL_JoystickOpen(dev);check(joy,"open test axis writer");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT,-32768);axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT,-32768);
    }
    void detach() {
        if(!joy) return;
        const auto instance=SDL_JoystickInstanceID(joy);
        SDL_JoystickClose(joy);joy=nullptr;
        // Device indices compact when another controller is removed.
        for(int i=0;i<SDL_NumJoysticks();++i) if(SDL_JoystickGetDeviceInstanceID(i)==instance) {
            check(!SDL_JoystickDetachVirtual(i),"detach virtual controller");return;
        }
    }
    ~Virtual(){if(joy) {try{detach();}catch(...) {}}}
    void button(int b,int value){check(!SDL_JoystickSetVirtualButton(joy,b,value),"inject virtual button");}
    void axis(int a,int value){check(!SDL_JoystickSetVirtualAxis(joy,a,value),"inject virtual axis");}
};
}
int with_external_owner() {
    Session s;
    // Never sample a contributor's real input; tests run only in an isolated
    // controller namespace, and skip before the NOVA backend opens any devices.
    if(SDL_NumJoysticks()!=0) {std::cerr<<"not an isolated controller namespace\n";return 77;}
    Virtual a;
    nova::Ppu p(8192);constexpr unsigned info=0x300,data=0x400;
    auto call=[&](unsigned nid,unsigned x=0,unsigned y=0) {
        p.gpr[3]=x;p.gpr[4]=y;nova::resolve_hle("sys_io",nid)(p);return p.gpr[3];
    };
    auto status=[&]{check(!call(0xa703a51d,info),"get info");return p.load(info+4);};
    auto get=[&](int port){check(!call(0x8b72cda1,port,data),"get data");return p.load(data);};
    unsetenv("NOVA_SDL_PAD");check(!call(0x1cf98800,2) && status()==0,"off path opened a pad");
    check(!call(0x4d9b75d5),"end disabled");
    setenv("NOVA_SDL_PAD","1",1);check(!call(0x1cf98800,2),"init enabled");
    constexpr unsigned old=0x600;
    auto id=[&](unsigned pos){return uint16_t(p.memory[old+pos]<<8|p.memory[old+pos+1]);};
    check(!call(0x3aaad464,old) && p.load(old+4)==1 && p.memory[old+520]==1 && !p.memory[old+521] &&
          id(12)==SDL_JoystickGetVendor(a.joy) && id(266)==SDL_JoystickGetProduct(a.joy),
          "legacy SDL port status or USB IDs differ from device");
    check(status()==1 && p.load(info+12)==3 && !p.load(info+16),"first SDL controller not connected");
    check(status()==1 && p.load(info+12)==1 && p.load(info+68)==3,"connection repeated or fake capabilities");
    check(get(0)==8 && get(0)==0,"first/unchanged report");
    a.button(SDL_CONTROLLER_BUTTON_A,1);a.button(SDL_CONTROLLER_BUTTON_DPAD_LEFT,1);
    a.axis(SDL_CONTROLLER_AXIS_LEFTX,32767);a.axis(SDL_CONTROLLER_AXIS_LEFTY,-32768);
    a.axis(SDL_CONTROLLER_AXIS_RIGHTX,-32768);a.axis(SDL_CONTROLLER_AXIS_RIGHTY,32767);
    // Original PPU instructions read SDL input through the real import, not a replay.
    nova::HybridModuleManager modules;modules.bind(0x100,"sys_io",0x8b72cda1);
    p.store(0x100,0x4e800020);p.store(0x40,0x38600000);p.store(0x44,0x38800000|data);
    p.store(0x48,0x480000b9);p.store(0x4c,0x80600000|(data+8));
    p.store(0x50,0x39600003);p.store(0x54,0x44000002);p.pc=0x40;
    check(nova::execute(p,32,&modules)==0x00800040 && p.load(data)==8 && p.load(data+12)==0x000000ff &&
          p.load(data+16)==0x00ff0000,"SDL face/dpad/axes not visible to PPU guest");
    check(get(0)==0,"same SDL input produced extra report");
    a.axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT,32767);
    check(!call(0xf83f8182,0,1) && get(0)==20 && (p.load(data+40)&65535)==255 &&
          (p.load(data+8)&2),"SDL trigger pressure or digital bit");
    Virtual b;b.button(SDL_CONTROLLER_BUTTON_Y,1);
    check(status()==2 && p.load(info+16)==3 && get(1)==8 && (p.load(data+8)&0xffff)==16,"second port");
    a.detach();
    check(!call(0x3aaad464,old) && !p.memory[old+520] && p.memory[old+521]==1 &&
          !id(12) && !id(266),"legacy SDL disconnect or port reordering");
    check(status()==1 && p.load(info+12)==2 && p.load(info+16)==1 && get(1)==0,
          "detach moved live second port");
    Virtual c;c.button(SDL_CONTROLLER_BUTTON_START,1);
    check(status()==2 && p.load(info+12)==3 && get(0)>0 && (p.load(data+8)>>16)==8 &&
          get(1)==0,"replacement did not use vacant port");
    c.detach();Virtual d;d.button(SDL_CONTROLLER_BUTTON_START,1);
    check(status()==2 && p.load(info+12)==3 && get(0)>0,"same-input replacement before next poll lost");
    check(!call(0x4d9b75d5) && (SDL_WasInit(SDL_INIT_GAMECONTROLLER)&SDL_INIT_GAMECONTROLLER),
          "pad end quit the test owner's SDL subsystem");
    check(!call(0x1cf98800,1) && status()==1 && get(0)==8 && !call(0x4d9b75d5),"session reopened");
    return 0;
}
int main() try {
    auto result=with_external_owner();if(result) return result;
    // No external joystick owner: NOVA initializes, polls and releases its own
    // subsystem while preserving independent SDL event registration/policy.
    check(!SDL_WasInit(SDL_INIT_JOYSTICK),"test-owned joystick subsystem leaked");
    setenv("SDL_AUDIODRIVER","dummy",1);
    check(SDL_InitSubSystem(SDL_INIT_AUDIO|SDL_INIT_EVENTS)==0,"init external dummy audio/events");
    SDL_AudioSpec spec{};spec.freq=48000;spec.format=AUDIO_S16SYS;spec.channels=2;spec.samples=256;
    const auto device=SDL_OpenAudioDevice(nullptr,0,&spec,nullptr,0);
    check(device && SDL_GetAudioDeviceStatus(device)==SDL_AUDIO_PAUSED,"open independent dummy audio queue");
    const auto type=SDL_RegisterEvents(1);
    SDL_Event sentinel{};sentinel.type=type;check(SDL_PushEvent(&sentinel)==1,"enqueue unrelated event");
    SDL_EventState(SDL_CONTROLLERAXISMOTION,SDL_ENABLE);
    nova::Ppu p(4096);
    auto call=[&](unsigned id,unsigned a){p.gpr[3]=a;nova::resolve_hle("sys_io",id)(p);return p.gpr[3];};
    check(!call(0x1cf98800,1) && !call(0xa703a51d,512) && !p.load(516),"empty backend startup");
    {
        Virtual hot;
        check(!call(0xa703a51d,512) && p.load(516)==1,"owned subsystem missed hotplug");
        hot.button(SDL_CONTROLLER_BUTTON_BACK,1);p.gpr[4]=768;
        check(!call(0x8b72cda1,0) && p.load(768)==8 && p.load(776)==0x10000,
              "manual polling missed input with event queue disabled");
    }
    check(!call(0xa703a51d,512) && !p.load(516) && !call(0x4d9b75d5,0),"owned subsystem detach");
    check(!SDL_WasInit(SDL_INIT_JOYSTICK) && SDL_WasInit(SDL_INIT_EVENTS) && SDL_HasEvent(type) &&
          SDL_EventState(SDL_CONTROLLERAXISMOTION,SDL_QUERY)==SDL_ENABLE,"another SDL client's state changed");
    check(SDL_GetAudioDeviceStatus(device)==SDL_AUDIO_PAUSED,"controller end closed independent audio");
    SDL_CloseAudioDevice(device);SDL_QuitSubSystem(SDL_INIT_AUDIO|SDL_INIT_EVENTS);
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
