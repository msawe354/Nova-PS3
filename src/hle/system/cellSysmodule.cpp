#include "hle/HLEModule.hpp"
namespace nova {
HostCall sysutil_function(uint32_t nid);
HostCall pad_function(uint32_t nid);
HostCall audio_function(uint32_t nid);
void release_audio(Ppu& p);
HostCall system_function(std::string_view name,uint32_t nid) {
    if(name=="cellAudio") return audio_function(nid);
    if(name=="cellSysutil") return sysutil_function(nid);
    if(name=="cellIo") return pad_function(nid);
    if(name!="cellSysmodule") return nullptr;
    if(nid==0x32267a31) return [](Ppu& p) {
        if(p.gpr[3]==0x11) {
            p.gpr[3]=p.sysutil.audio.loaded?0x80012002:0;
            p.sysutil.audio.loaded=true;
            return;
        }
        if(p.gpr[3]==0x17) {
            p.gpr[3]=p.sysutil.io?0x80012002:0;
            p.sysutil.io=true;
            return;
        }
        if(p.gpr[3]!=0x15) throw std::runtime_error("unimplemented system module "+std::to_string(p.gpr[3]));
        p.gpr[3]=p.sysutil.loaded?0x80012002:0;
        p.sysutil.loaded=true;
    };
    if(nid==0x5a59e258) return [](Ppu& p) {
        if(p.gpr[3]==0x11) { p.gpr[3]=p.sysutil.audio.loaded?0:0x80012003; return; }
        if(p.gpr[3]==0x17) { p.gpr[3]=p.sysutil.io?0:0x80012003; return; }
        p.gpr[3]=p.gpr[3]!=0x15?0x80012001:p.sysutil.loaded?0:0x80012003;
    };
    if(nid==0x112a5ee9) return [](Ppu& p) {
        if(p.gpr[3]==0x11) {
            p.gpr[3]=p.sysutil.audio.loaded?0:0x80012003;
            release_audio(p);
            p.sysutil.audio.loaded=false;
            return;
        }
        if(p.gpr[3]==0x17) {
            p.gpr[3]=p.sysutil.io?0:0x80012003;
            p.sysutil.io=false;
            p.sysutil.ports=0;
            return;
        }
        if(p.gpr[3]!=0x15) {p.gpr[3]=0x80012001;return;}
        p.gpr[3]=p.sysutil.loaded?0:0x80012003;
        p.sysutil.loaded=false;
        p.sysutil.callbacks={};
        p.sysutil.pending.clear();
    };
    return nullptr;
}
}
