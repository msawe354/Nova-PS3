#include "hle/HLEModule.hpp"
#include "hle/system/MsgDialog.hpp"
#include "hle/system/SysutilCallback.hpp"
#include <algorithm>
#include <cstdlib>
namespace nova {
std::optional<SysutilCallbackEntry> sysutil_descriptor(const Ppu& p,uint64_t ptr) {
    if(!ptr || (ptr&3) || ptr>UINT32_MAX-7) return {};
    try {
        auto word=[&](uint64_t at){return p.read_word(at,MemoryManager::Read);};
        const auto entry=word(ptr),toc=word(ptr+4);
        if(entry && !(entry&3) && p.can_fetch(entry))return SysutilCallbackEntry{entry,toc};
        if(entry || toc)return {}; // never repair a malformed compact descriptor
        auto it=p.plain_opd.find(uint32_t(ptr));
        if(it==p.plain_opd.end())return {};
        const auto& original=it->second;
        const uint64_t at=original.address;
        // Check all six words at use time. Neither an arbitrary preceding
        // address nor a guest rewrite acquires loader-proven provenance.
        if(word(at) || word(at+4)!=original.entry || word(at+8) ||
           word(at+12)!=original.toc || !p.can_fetch(original.entry))return {};
        return SysutilCallbackEntry{original.entry,original.toc};
    } catch(const std::out_of_range&) {return {};}
}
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
    if(r[3]>=4 || (add && (r[5]>UINT32_MAX || !sysutil_descriptor(p,r[4])))) {r[3]=0x8002b102;return;}
    auto& slot=p.sysutil.callbacks[r[3]];
    if(add) slot={uint32_t(r[4]),uint32_t(r[5])};
    else slot={};
    r[3]=0;
}
void finish(Ppu& p,uint32_t status) {
    auto& active=p.sysutil.dispatch;
    const auto call=*active;
    if(call.entered) {
        p.gpr[1]=call.sp;p.gpr[2]=call.toc;p.lr=call.lr;
        p.pc=call.lr&~uint64_t(3);
    }
    p.gpr[3]=status;
    active.reset();
}
bool callback(Ppu& p,uint32_t descriptor,uint64_t a,uint64_t b,uint64_t c=0) {
    auto target=sysutil_descriptor(p,descriptor);
    auto& call=*p.sysutil.dispatch;
    constexpr unsigned size=128;
    if(!target || call.sp<size || call.sp>UINT32_MAX || (call.sp&15)) return false;
    const auto frame=call.sp-size;
    // Validate the complete guest-effective frame before writing any bytes.
    uint64_t phys;
    try {phys=p.translate(frame,size,MemoryManager::Write);}
    catch(const std::out_of_range&) {return false;}
    std::fill_n(p.memory.data()+phys,size,0);
    p.store(frame+4,call.sp); // big-endian 64-bit back chain (guest address is 32-bit)
    p.gpr[1]=frame;p.gpr[2]=target->toc;p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;
    p.lr=sysutil_return_pc;p.pc=target->entry;
    call.entered=true;
    return true;
}
void dispatch(Ppu& p) {
    auto& ctx=p.sysutil;
    while(ctx.dispatch->event_count && !ctx.pending.empty()) {
        auto& event=ctx.pending.front();
        if(event.direct) {
            auto reply=event;
            ctx.pending.pop_front();
            --ctx.dispatch->event_count;
            if(!callback(p,reply.direct,reply.status,reply.param)) finish(p,0x8002b102);
            return;
        }
        while(event.next<ctx.callbacks.size()) {
            auto cb=ctx.callbacks[event.next++];
            if(!cb.descriptor) continue;
            if(!callback(p,cb.descriptor,event.status,event.param,cb.data)) finish(p,0x8002b102);
            return;
        }
        ctx.pending.pop_front();
        --ctx.dispatch->event_count;
    }
    finish(p,0);
}
void poll(Ppu& p) {
    auto& ctx=p.sysutil;
    // A nested CheckCallback cannot take ownership of the active guest frame.
    // The outer poll continues with its original event batch on guest return.
    if(ctx.dispatch) {p.gpr[3]=0;return;}
    poll_dialog_events(p);
    if(ctx.process_exit) {p.gpr[3]=0;return;}
    ctx.dispatch.emplace(SysutilContext::CallbackDispatch{p.gpr[1],p.gpr[2],p.lr,p.id,ctx.pending.size()});
    dispatch(p);
}
}
void resume_sysutil(Ppu& p) {
    if(!p.sysutil.dispatch || p.sysutil.dispatch->owner!=p.id)
        throw std::runtime_error("invalid sysutil callback return");
    dispatch(p);
}
HostCall sysutil_function(uint32_t nid) {
    extern HostCall dialog_function(uint32_t);
    extern HostCall audio_out_function(uint32_t);
    if(auto f=dialog_function(nid)) return f;
    if(auto f=audio_out_function(nid)) return f;
    extern HostCall display_function(uint32_t);
    if(auto f=display_function(nid)) return f;
    if(nid==0x40e895d3) return system_int;
    extern void system_param_string(Ppu&);
    if(nid==0x938013a0) return system_param_string;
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
