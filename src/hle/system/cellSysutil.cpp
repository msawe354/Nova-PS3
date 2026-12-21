#include "hle/HLEModule.hpp"
#include <cstdlib>
namespace nova {
bool poll_dialog(Ppu&);
namespace {
void system_int(Ppu& p) {
    if(!p.gpr[4]) {p.gpr[3]=0x8002b102;return;}
    uint32_t value=0;
    // Local virtual console: UTC, offline profile, 24-hour time, Cross confirms.
    switch(p.gpr[3]) {
    case 0x111: {
        auto lang=std::getenv("NOVA_LANG");
        value=lang && std::string_view(lang)=="ru"?8:1;
        break;
    }
    case 0x112:case 0x114:case 0x115:case 0x152:value=1;break;
    case 0x116:case 0x117:case 0x121:case 0x123:case 0x125:
    case 0x141:case 0x151:case 0x156:case 0x157:break;
    default:p.gpr[3]=0x8002b102;return;
    }
    p.store(p.gpr[4],value);
    p.gpr[3]=0;
}
template<bool add> void registration(Ppu& p) {
    auto& r=p.gpr;
    if(r[3]>=4 || (add && !r[4])) {r[3]=0x8002b102;return;}
    auto& slot=p.sysutil.callbacks[r[3]];
    if(add) {
        p.pages.require(r[4],8,MemoryManager::Read);
        slot={uint32_t(r[4]),uint32_t(r[5])};
    } else slot={};
    r[3]=0;
}
void poll(Ppu& p) {
    if(poll_dialog(p)) return;
    auto& ctx=p.sysutil;
    while(!ctx.pending.empty()) {
        auto& event=ctx.pending.front();
        while(event.next<ctx.callbacks.size()) {
            auto cb=ctx.callbacks[event.next++];
            if(!cb.descriptor) continue;
            auto entry=p.load(cb.descriptor);
            p.fetch(entry);
            p.gpr[2]=p.load(cb.descriptor+4);
            p.gpr[3]=event.status; p.gpr[4]=event.param; p.gpr[5]=cb.data;
            p.pc=entry;
            return;
        }
        ctx.pending.pop_front();
    }
    p.gpr[3]=0;
}
}
HostCall sysutil_function(uint32_t nid) {
    extern HostCall dialog_function(uint32_t);
    extern HostCall audio_out_function(uint32_t);
    if(auto f=dialog_function(nid)) return f;
    if(auto f=audio_out_function(nid)) return f;
    extern HostCall display_function(uint32_t);
    if(auto f=display_function(nid)) return f;
    if(nid==0x40e895d3) return system_int;
    extern HostCall savedata_function(uint32_t);
    if(auto f=savedata_function(nid)) return f;
    extern HostCall cache_function(uint32_t);
    if(auto f=cache_function(nid)) return f;
    switch(nid) {
    case 0x9d98afa0:return registration<true>;
    case 0x02ff3c1b:return registration<false>;
    case 0x189a74da:return poll;
    default:return nullptr;
    }
}
}
