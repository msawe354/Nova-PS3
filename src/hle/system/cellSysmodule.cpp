#include "diagnostics/Missing.hpp"
#include "hle/HLEModule.hpp"
#include "filesystem/VFSFileTable.hpp"
#include "hle/media/HostVideoModule.hpp"
#ifdef NOVA_NATIVE_VDEC
#include "hle/media/GuestVdec.hpp"
#endif
#include "hle/storage/cellGameData.hpp"
#include "rsx/RSXContext.hpp"
#include "storage/trophies/TrophyDatabase.hpp"
namespace nova {
HostCall sysutil_function(uint32_t nid);
HostCall pad_function(uint32_t nid);
HostCall kb_function(uint32_t nid);
HostCall gcm_function(uint32_t nid);
HostCall pamf_function(uint32_t nid);
HostCall audio_function(uint32_t nid);
HostCall spurs_function(uint32_t nid);
HostCall fs_function(uint32_t nid);
HostCall np_function(uint32_t nid);
HostCall offline_net_function(uint32_t nid);
HostCall trophy_function(uint32_t nid);
HostCall game_function(uint32_t nid);
HostCall video_function(uint32_t nid);
std::shared_ptr<HostVideoModule> create_decoder(unsigned index);
void release_audio(Ppu& p);
void release_gcm(Ppu& p);
namespace {
constexpr uint32_t duplicate=0x80012001,unknown=0x80012002,unloaded=0x80012003;
bool* flag(SysutilContext& s,uint64_t id) {
    switch(id) {
    case 0: return &s.net.loaded;
    case 0xa: return &s.spurs;
    case 0xe: return &s.fs;
    case 0x10: return &s.gcm.loaded;
    case 0x11: return &s.audio.loaded;
    case 0x12: return &s.pamf;
    case 0x15: return &s.loaded;
    case 0x16: return &s.np.loaded;
    case 0xf035: return &s.trophy.loaded;
    case 0x3e: return &s.game;
    case 0x31: return &s.avconf;
    case 0x17: return &s.io;
    default: return nullptr;
    }
}
bool missing_module(Ppu& p,bool* loaded) {
    if(loaded || !explore_missing()) return false;
    missing_calls().guest("sysmodule "+std::to_string(p.gpr[3]),p.gpr);
    p.gpr[3]=0;
    return true;
}
void unload(Ppu& p) {
    auto& s=p.sysutil;
    auto id=p.gpr[3];
    auto loaded=flag(s,id);
    if(missing_module(p,loaded)) return;
    if(!loaded || !*loaded) {p.gpr[3]=loaded?unloaded:unknown; return;}
    if(id==0 && s.net.pool) {p.gpr[3]=0x80012004;return;}
    if(id==0xf035 && s.trophy.db && s.trophy.db->current) {p.gpr[3]=0x80012004;return;}
    if(id==0xa && s.scheduler) {p.gpr[3]=0x80012004;return;}
    if(id==0x10 && s.gcm.context && s.gcm.context->interrupted) {p.gpr[3]=0x80012004;return;}
    *loaded=false;
    switch(id) {
    // Unloading the library closes descriptors, not the mounted volume.
    case 0xe: if(s.files) s.files->slots={}; break;
    case 0x10: release_gcm(p); break;
    case 0x11: release_audio(p); break;
    case 0x15: s.callbacks={}; s.pending.clear(); s.dialog.reset(); break;
    case 0x16: s.np={}; break;
    case 0xf035: s.trophy={}; break;
    case 0x3e: reset_game_data_request(p); break;
    case 0x17: pad_function(0x4d9b75d5)(p);s.keyboard={};break;
    }
    p.gpr[3]=0;
}
}
HostCall system_function(std::string_view name,uint32_t nid) {
    if(name=="cellSysutilAvconfExt") return video_function(nid);
    if(name=="cellGame") return game_function(nid);
    if(name=="sceNpTrophy") return trophy_function(nid);
    if(name=="sys_net") return offline_net_function(nid);
    if(name=="sceNp") return np_function(nid);
    if(name=="cellFs" || name=="sys_fs") return fs_function(nid);
    if(name=="cellSpurs") return spurs_function(nid);
    if(name=="cellGcmSys") return gcm_function(nid);
#ifdef NOVA_NATIVE_VDEC
    if(name=="libvdec" || name=="cellVdec")return vdec_function(nid);
#endif
    if(name=="cellPamf") return pamf_function(nid);
    if(name=="cellAudio") return audio_function(nid);
    if(name=="cellSysutil") return sysutil_function(nid);
    if(name=="cellIo" || name=="sys_io") {if(auto fn=pad_function(nid)) return fn;return kb_function(nid); }
    if(name!="cellSysmodule") return nullptr;
    if(nid==0x63ff6ff9) return [](Ppu& p) {
        // Automatic loads can precede explicit initialization.
        p.gpr[3]=p.sysutil.modules_initialized?duplicate:0;
        p.sysutil.modules_initialized=true;
    };
    if(nid==0x96c07adf) return [](Ppu& p) {
        auto& s=p.sysutil;
        if(!s.modules_initialized) {p.gpr[3]=unloaded;return;}
        for(const auto& v:s.video) if(v && v->has_guest_clients()) {p.gpr[3]=0x800120ff;return;}
        if(s.net.pool || s.scheduler || (s.gcm.context && s.gcm.context->interrupted) ||
           (s.trophy.db && s.trophy.db->current)) {p.gpr[3]=0x80012004;return;}
        for(unsigned id:{0,0xe,0x10,0x11,0x12,0x15,0x16,0x17,0x31,0x3e,0xf035,0xa}) {
            if(*flag(s,id)) {
                p.gpr[3]=id;
                unload(p);
            }
        }
        s.video={};
        s.modules_initialized=false;
        p.gpr[3]=0;
    };
    if(nid==0x32267a31) return [](Ppu& p) {
        auto id=p.gpr[3];
        if(id==0x24 || id==0x25) {
            auto& decoder=p.sysutil.video[id-0x24];
            if(decoder) {p.gpr[3]=duplicate;return;}
            decoder=create_decoder(id-0x24);
            p.gpr[3]=0;
            return;
        }
        auto loaded=flag(p.sysutil,p.gpr[3]);
        if(missing_module(p,loaded)) return;
        if(!loaded) throw std::runtime_error("unimplemented system module "+std::to_string(p.gpr[3]));
        p.gpr[3]=*loaded?duplicate:0;
        *loaded=true;
    };
    if(nid==0x5a59e258) return [](Ppu& p) {
        auto id=p.gpr[3];
        if(id==0x24 || id==0x25) {p.gpr[3]=p.sysutil.video[id-0x24]?0:unloaded;return;}
        auto loaded=flag(p.sysutil,p.gpr[3]);
        if(missing_module(p,loaded)) return;
        p.gpr[3]=!loaded?unknown:*loaded?0:unloaded;
    };
    if(nid==0x112a5ee9) return [](Ppu& p) {
        auto id=p.gpr[3];
        if(id!=0x24 && id!=0x25) return unload(p);
        auto& decoder=p.sysutil.video[id-0x24];
        if(decoder && decoder->has_guest_clients()) {p.gpr[3]=0x800120ff;return;}
        p.gpr[3]=decoder?0:unloaded;
        decoder.reset();
    };
    return nullptr;
}
}
