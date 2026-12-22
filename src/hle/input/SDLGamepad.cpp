#include "cpu/ppu/PPU.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace nova {
// Each active emulation session owns its handles and exactly one SDL subsystem reference.
struct SdlPadHost {
    struct Close {void operator()(SDL_GameController* g) const {SDL_GameControllerClose(g);}};
    using Handle=std::unique_ptr<SDL_GameController,Close>;
    struct Slot {Handle pad; SDL_JoystickID id=-1;};
    std::array<Slot,7> slots{};
    // Save only the event types changed by our polling backend. Other SDL
    // consumers can own audio/window/event state independently of the gamepad.
    static constexpr Uint32 events[]={SDL_JOYAXISMOTION,SDL_JOYBALLMOTION,SDL_JOYHATMOTION,
        SDL_JOYBUTTONDOWN,SDL_JOYBUTTONUP,SDL_JOYDEVICEADDED,SDL_JOYDEVICEREMOVED,
        SDL_CONTROLLERAXISMOTION,SDL_CONTROLLERBUTTONDOWN,SDL_CONTROLLERBUTTONUP,SDL_CONTROLLERDEVICEADDED,
        SDL_CONTROLLERDEVICEREMOVED,SDL_CONTROLLERDEVICEREMAPPED,SDL_CONTROLLERTOUCHPADDOWN,
        SDL_CONTROLLERTOUCHPADMOTION,SDL_CONTROLLERTOUCHPADUP,SDL_CONTROLLERSENSORUPDATE
#if SDL_VERSION_ATLEAST(2,24,0)
        ,SDL_JOYBATTERYUPDATED
#endif
    };
    std::array<Uint8,std::size(events)> previous_events{};
    bool ready{},own_events{};
    SdlPadHost() {
        const bool had_joystick=SDL_WasInit(SDL_INIT_JOYSTICK)!=0;
        ready=SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)==0;
        // We poll. Don't enqueue unconsumed axis/button events when this is the
        // sole controller consumer; leave an existing SDL client's event policy alone.
        own_events=ready && !had_joystick;
        if(own_events) for(size_t i=0;i<std::size(events);++i)
            previous_events[i]=SDL_EventState(events[i],SDL_IGNORE);
    }
    ~SdlPadHost() {
        for(auto& slot:slots) slot.pad.reset();
        if(own_events) for(size_t i=0;i<std::size(events);++i)
            if(previous_events[i]==SDL_ENABLE && SDL_EventState(events[i],SDL_QUERY)==SDL_IGNORE)
                SDL_EventState(events[i],SDL_ENABLE);
        if(ready) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    }
    void refresh(unsigned ports) {
        SDL_GameControllerUpdate();
        for(auto& slot:slots)
            if(slot.pad && !SDL_GameControllerGetAttached(slot.pad.get())) {slot.pad.reset();slot.id=-1;}
        const auto end=slots.begin()+ports;
        const int devices=SDL_NumJoysticks();
        for(int index=0;index<devices;++index) {
            auto free=std::find_if(slots.begin(),end,[](const Slot& s){return !s.pad;});
            if(free==end) break;
            const auto id=SDL_JoystickGetDeviceInstanceID(index);
            if(id<0 || std::any_of(slots.begin(),end,[&](const Slot& s){return s.pad && s.id==id;}) ||
               !SDL_IsGameController(index)) continue;
            Handle pad(SDL_GameControllerOpen(index));if(!pad) continue;
            free->id=SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad.get()));
            free->pad=std::move(pad);
        }
    }
};
bool sample_sdl_pad(Ppu& p,unsigned port,PadSample& out) {
    auto& backend=p.sysutil.sdl_pads;
    if(!backend) {
        const auto opt=std::getenv("NOVA_SDL_PAD");
        if(!opt || std::string_view(opt)!="1") return false;
        backend=std::make_shared<SdlPadHost>();
    }
    if(!backend->ready || port>=p.sysutil.ports || p.sysutil.ports>backend->slots.size()) return false;
    backend->refresh(p.sysutil.ports);
    const auto& slot=backend->slots[port];
    const auto g=slot.pad.get();if(!g) return false;
    auto button=[g](SDL_GameControllerButton key){return SDL_GameControllerGetButton(g,key)!=0;};
    auto axis=[g](SDL_GameControllerAxis key){return SDL_GameControllerGetAxis(g,key);};
    auto trigger=[&](SDL_GameControllerAxis key) {
        return static_cast<uint8_t>((std::max<int>(0,axis(key))*255+16383)/32767);
    };
    out={};out.source_id=uint32_t(slot.id)+1u;
    out.vendor=SDL_GameControllerGetVendor(g);out.product=SDL_GameControllerGetProduct(g);
    out.d1=button(SDL_CONTROLLER_BUTTON_BACK)|(button(SDL_CONTROLLER_BUTTON_LEFTSTICK)<<1)|
        (button(SDL_CONTROLLER_BUTTON_RIGHTSTICK)<<2)|(button(SDL_CONTROLLER_BUTTON_START)<<3)|
        (button(SDL_CONTROLLER_BUTTON_DPAD_UP)<<4)|(button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)<<5)|
        (button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)<<6)|(button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)<<7);
    out.lt=trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT);out.rt=trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    out.d2=(out.lt>30)|((out.rt>30)<<1)|(button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)<<2)|
        (button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)<<3)|(button(SDL_CONTROLLER_BUTTON_Y)<<4)|
        (button(SDL_CONTROLLER_BUTTON_B)<<5)|(button(SDL_CONTROLLER_BUTTON_A)<<6)|(button(SDL_CONTROLLER_BUTTON_X)<<7);
    // SDL's Y axes, like the guest report, increase downwards (unlike XInput).
    out.rx=pad_axis(axis(SDL_CONTROLLER_AXIS_RIGHTX),false);out.ry=pad_axis(axis(SDL_CONTROLLER_AXIS_RIGHTY),false);
    out.lx=pad_axis(axis(SDL_CONTROLLER_AXIS_LEFTX),false);out.ly=pad_axis(axis(SDL_CONTROLLER_AXIS_LEFTY),false);
    return true;
}
}
