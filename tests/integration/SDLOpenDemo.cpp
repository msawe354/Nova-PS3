#include "application/Application.hpp"
#include "application/cli/CommandLineOptions.hpp"
#include <SDL.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
struct SdlSession {
    bool active=SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)==0;
    ~SdlSession(){if(active) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);}
};
struct VirtualPad {
    int index=-1;
    SDL_Joystick* writer{};
    ~VirtualPad() {
        auto joy=writer;writer=nullptr;
        if(joy) SDL_JoystickClose(joy);
        if(index>=0) SDL_JoystickDetachVirtual(index);
    }
    bool started{},failed{};
    // Runs on the SDL update path. Wait for the actual scanout rather than time
    // or poll count, then signal Start through SDL (never modify guest state).
    static void SDLCALL update(void* data) noexcept {
        auto& v=*static_cast<VirtualPad*>(data);
        if(!v.writer || v.started || v.failed) return;
        try {
            for(const auto& f:std::filesystem::directory_iterator(".")) {
                const auto name=f.path().filename().string();
                if(name.starts_with("nova-scanout-") && f.path().extension()==".bmp" &&
                   f.file_size()==54+128*72*4) {
                    v.failed=SDL_JoystickSetVirtualButton(v.writer,SDL_CONTROLLER_BUTTON_START,1)!=0;
                    v.started=!v.failed;
                    return;
                }
            }
        } catch(...) {v.failed=true;}
    }
};
}
int main(int argc,char** argv) try {
    if(argc!=2) return 2;
    const std::string_view route=argv[1];
    if(route!="left" && route!="right" && route!="center") return 2;
    SdlSession session;if(!session.active) return 3;
    if(SDL_NumJoysticks()!=0) return 77;
    VirtualPad v;SDL_VirtualJoystickDesc desc{};
    desc.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;desc.type=SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes=SDL_CONTROLLER_AXIS_MAX;desc.nbuttons=SDL_CONTROLLER_BUTTON_MAX;
    desc.userdata=&v;desc.Update=VirtualPad::update;
    v.index=SDL_JoystickAttachVirtualEx(&desc);
    if(v.index<0 || !SDL_IsGameController(v.index) || !(v.writer=SDL_JoystickOpen(v.index))) return 4;
    if(route!="center" && SDL_JoystickSetVirtualButton(v.writer,
        route=="left"?SDL_CONTROLLER_BUTTON_DPAD_LEFT:SDL_CONTROLLER_BUTTON_DPAD_RIGHT,1)) return 5;
    char flag[]="--elf",elf[]=NOVA_OPEN_DEMO_FILE;char* args[]={flag,elf};
    const auto options=nova::parse_command_line(args);
    if(!options || !options->pad_replay.empty()) return 6;
    const int host=nova::run(*options,std::cout);
    if(v.failed || !v.started || host!=0) return 7;
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
