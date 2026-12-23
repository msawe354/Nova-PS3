#include "hle/media/GuestVdec.hpp"
#include "hle/media/NativeVdecSession.hpp"
#include "hle/system/SysutilCallback.hpp"
#include "memory/GuestSpan.hpp"
#include <array>
#include <map>

namespace nova::media {
struct GuestVdecService {
    struct Slot {
        uint32_t worker,entry,toc,data,sp,workspace,size;
        bool parked;
        std::unique_ptr<NativeVdecSession> session;
    };
    std::map<uint32_t,Slot> slots;
};
}
namespace nova {
namespace {
using namespace media;
using Slot=GuestVdecService::Slot;
constexpr uint32_t arg=0x80610101,seq=0x80610102,busy=0x80610103,
    empty=0x80610104,decode_error=0x80610105;
uint32_t status(NativeVdecSession::Status s) {
    using S=NativeVdecSession::Status;
    switch(s) {
    case S::Ok:return 0;case S::Argument:return arg;case S::Sequence:return seq;
    case S::Busy:return busy;case S::Empty:return empty;case S::DecodeError:return decode_error;
    }
    return decode_error;
}
template<size_t N> std::array<uint32_t,N> words(Ppu& p,uint64_t base) {
    if(!base || (base&3))throw std::out_of_range("invalid guest video descriptor");
    GuestSpan<MemoryManager::Read> r(p,base,N*4);std::array<uint32_t,N> w{};
    size_t i=0;r.read(p,[&](auto part){for(auto v:part){auto& x=w[i/4];x=(x<<8)|v;++i;}});
    return w;
}
std::shared_ptr<const NativeVideoModule> owner(const Ppu& p,uint32_t id) {
    for(auto codec:{VideoCodec::Mpeg2,VideoCodec::AvcAnnexB}) {
        auto m=native_vdec_module(p,codec);
        if(m && m->guest && m->guest->slots.contains(id))return m;
    }
    return {};
}
bool overlap(uint64_t a,uint64_t as,uint64_t b,uint64_t bs) {
    return a<b+bs && b<a+as;
}
uint32_t open_decoder(Ppu& p) {
    const auto type=words<2>(p,p.gpr[3]);const auto cfg=words<6>(p,p.gpr[4]);const auto cb=words<2>(p,p.gpr[5]);
    const auto out=p.gpr[6];
    std::optional<Mpeg2OpenLevel> level;
    if(type[0]==0) {
        if(type[1]!=uint32_t(Mpeg2OpenLevel::Main) && type[1]!=uint32_t(Mpeg2OpenLevel::High))return arg;
        level=static_cast<Mpeg2OpenLevel>(type[1]);
    } else if(type[0]!=1 || (type[1]!=30 && type[1]!=42))return arg;
    auto module=native_vdec_module(p,type[0]?VideoCodec::AvcAnnexB:VideoCodec::Mpeg2);
    if(!module)return seq;
    const auto target=sysutil_descriptor(p,cb[0]);
    // This subset accepts simple, mapped guest workspace and a single SPU hint.
    // It uses the first 8 bytes to create its persistent callback worker.
    if(!target || !out || (out&3) || out>=0x30000000 || !cfg[0] || (cfg[0]&127) ||
       cfg[0]>=0x30000000 || cfg[1]<8 || uint64_t(cfg[0])+cfg[1]>0x30000000 ||
       cfg[2]>3071 || cfg[3]<4096 || cfg[3]>1024*1024 || cfg[4]>255 || cfg[5]!=1 ||
       overlap(out,4,cfg[0],cfg[1])) return arg;
    // The decoder workspace is guest-owned until Close. Disallow aliases of
    // the live control structures and other instances' workspace.
    for(auto [base,len]:std::array<std::pair<uint64_t,uint32_t>,5>{{
        {p.gpr[3],8},{p.gpr[4],24},{p.gpr[5],8},{cb[0],8},{target->entry,4}}})
        if(overlap(cfg[0],cfg[1],base,len) || overlap(out,4,base,len))return arg;
    for(auto codec:{VideoCodec::Mpeg2,VideoCodec::AvcAnnexB}) {
        auto provider=native_vdec_module(p,codec);
        if(!provider || !provider->guest)continue;
        for(auto& [_,slot]:provider->guest->slots)
            if(overlap(cfg[0],cfg[1],slot.workspace,slot.size) ||
               overlap(out,4,slot.workspace,slot.size))return arg;
    }
    GuestSpan<MemoryManager::Write> result(p,out,4),workspace(p,cfg[0],cfg[1]);
    if(p.sysutil.video_serial>=0x3fffffff || (module->guest && module->guest->slots.size()>=8))return busy;
    const auto id=0x40000000|++p.sysutil.video_serial;
    auto service=module->guest?module->guest:std::make_shared<GuestVdecService>();
    auto [it,ok]=service->slots.emplace(id,Slot{0,target->entry,target->toc,cb[1],0,cfg[0],cfg[1],true,module->open(level)});
    if(!ok)return busy;
    const auto old=p.gpr;
    p.gpr[3]=cfg[0];p.gpr[4]=cb[0];p.gpr[5]=id;p.gpr[6]=cfg[2];p.gpr[7]=cfg[3];p.gpr[8]=0;
    try {p.threads.create(p);}
    catch(...) {p.gpr=old;service->slots.erase(it);throw;}
    const bool created=p.gpr[3]==0;p.gpr=old;
    if(!created){service->slots.erase(it);return busy;}
    const auto worker=p.load(cfg[0]+4);
    auto& thread=p.threads.other.at(worker);thread.pc=vdec_callback_return;thread.deadline=UINT64_MAX;
    it->second.worker=worker;it->second.sp=uint32_t(thread.gpr[1]);
    module->guest=service;p.store(out,id);return 0;
}
void wake(Ppu& p,Slot& slot) {
    if(!slot.parked)return;
    auto it=p.threads.other.find(slot.worker);
    if(it==p.threads.other.end())throw std::runtime_error("missing guest video worker");
    it->second.deadline=0;slot.parked=false;p.threads.reschedule=true;
}
enum class Op {Close,Start,Decode,End,Picture};
template<Op op> uint32_t command(Ppu& p) {
    if(p.gpr[3]>UINT32_MAX)return arg;
    const auto id=uint32_t(p.gpr[3]);auto module=owner(p,id);
    if(!module)return arg;
    auto& service=*module->guest;auto& slot=service.slots.at(id);
    if constexpr(op==Op::Close) {
        if(!slot.parked || !slot.session->can_close())return busy;
        auto& thread=p.threads.other.at(slot.worker);
        thread.pc=ThreadState::return_pc;thread.deadline=0;thread.gpr[3]=0;p.threads.reschedule=true;
        service.slots.erase(id);
        if(service.slots.empty())module->guest.reset();
        return 0;
    } else if constexpr(op==Op::Start) {
        const auto result=slot.session->start();
        if(slot.session->has_events())wake(p,slot);
        return status(result);
    } else if constexpr(op==Op::Picture) {
        return status(slot.session->picture(p,p.gpr[4],p.gpr[5]));
    } else {
        if constexpr(op==Op::Decode)if(p.gpr[4]!=0)return arg;
        const auto result=op==Op::End?slot.session->end():slot.session->decode(p,p.gpr[5]);
        if(slot.session->has_events())wake(p,slot);
        return status(result);
    }
}
template<uint32_t(*fn)(Ppu&)>void checked(Ppu& p) {
    try {p.gpr[3]=fn(p);} catch(const std::out_of_range&){p.gpr[3]=arg;}
}
}
void resume_vdec_callback(Ppu& p) {
    using namespace media;
    for(auto codec:{VideoCodec::Mpeg2,VideoCodec::AvcAnnexB}) {
        auto m=native_vdec_module(p,codec);if(!m || !m->guest)continue;
        for(auto& [id,slot]:m->guest->slots)if(slot.worker==p.id) {
            const auto event=slot.session->pop_event();
            if(!event){slot.parked=true;p.deadline=UINT64_MAX;p.threads.reschedule=true;return;}
            using E=NativeVdecSession::Event;
            const unsigned kind=*event==E::AuDone?0:*event==E::Picture?1:*event==E::SequenceDone?2:3;
            p.gpr[1]=slot.sp;p.gpr[2]=slot.toc;p.gpr[3]=id;p.gpr[4]=kind;
            p.gpr[5]=kind==3?decode_error:0;p.gpr[6]=slot.data;
            p.pc=slot.entry;p.lr=vdec_callback_return;return;
        }
    }
    throw std::runtime_error("invalid guest video callback return");
}
HostCall vdec_function(uint32_t nid) {
    switch(nid) {
    case 0xb6bbcd5d:return checked<open_decoder>;
    case 0x16698e83:return checked<command<Op::Close>>;
    case 0xc757c2aa:return checked<command<Op::Start>>;
    case 0x2bf4ddd2:return checked<command<Op::Decode>>;
    case 0x807c861a:return checked<command<Op::Picture>>;
    case 0x824433f0:return checked<command<Op::End>>;
    default:return nullptr;
    }
}
}
