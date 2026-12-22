#include "../fixtures/VdecModuleGuest.hpp"
#include "hle/media/NativeVdecSession.hpp"
#include "media/AvcAnnexBUnits.hpp"
#include "media/Mpeg2AccessUnits.hpp"
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
using namespace nova::media;
using S=NativeVdecSession::Status;
using E=NativeVdecSession::Event;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
}
int main(int argc,char** argv) try {
    check(argc==4,"expected codec, ES/PS and original YUV");
    const bool avc=std::string_view(argv[1])=="avc";
    const auto kind=avc?VideoCodec::AvcAnnexB:VideoCodec::Mpeg2;
    auto p=vdec_test::load_video_module(avc);
    auto module=native_vdec_module(p,kind);check(bool(module),"missing actual native module");
    check(!native_vdec_module(p,avc?VideoCodec::Mpeg2:VideoCodec::AvcAnnexB),"wrong codec loaded");
    auto active=module->open(),other=module->open();
    constexpr unsigned au=0x100,fmt=0x140,data=0x1000,pixels=0x10000;
    p.store(au,data);for(unsigned off:{8u,12u,16u,20u})p.store(au+off,UINT32_MAX);
    p.store(fmt,3);p.store(fmt+4,1);
    check(active->decode(p,au)==S::Sequence && active->end()==S::Sequence &&
          active->picture(p,fmt,pixels)==S::Sequence && !active->pop_event(),"idle sequence accepted work");
    check(active->start()==S::Ok && active->start()==S::Sequence && active->picture(p,fmt,pixels)==S::Empty,
          "bad start or false initial picture");
    check(other->start()==S::Ok && other->end()==S::Ok && other->pop_event()==E::SequenceDone &&
          !other->pop_event() && !active->pop_event(),"independent sessions mixed notifications");
    check(active->decode(p,UINT32_MAX)==S::Argument && !active->pop_event(),"bad guest descriptor consumed input");

    std::ifstream file(argv[2],std::ios::binary),oracle(argv[3],std::ios::binary);
    check(file && oracle,"missing generated input or reference");
    auto read=[&](std::span<uint8_t> out){file.read(reinterpret_cast<char*>(out.data()),out.size());return size_t(file.gcount());};
    MpegProgramStream ps(read);
    std::optional<Mpeg2AccessUnits> mpeg;
    std::optional<AvcAnnexBUnits> h264;
    if(avc)h264.emplace(read);else mpeg.emplace(ps,0xe0);
    size_t au_count=0,frames=0,done=0,out=0,eos=0,busy=0;
    auto collect=[&]() {
        while(auto e=active->pop_event()) {
            if(*e==E::AuDone)++done;else if(*e==E::Picture)++out;else if(*e==E::SequenceDone)++eos;
            else throw std::runtime_error("unexpected native decoder failure event");
        }
    };
    auto consume=[&]() {
        while(auto pic=active->peek()) {
            const size_t n=pic->samples.size();
            check(n==(avc?128*72:98*66)*3/2,"bad decoded picture size");
            const auto before=active->pending();
            check(active->picture(p,fmt,pixels+4)==S::Argument && active->pending()==before,
                  "failed picture delivery lost the queue head");
            check(active->picture(p,fmt,pixels)==S::Ok,"could not deliver actual guest picture");
            std::vector<uint8_t> want(n);oracle.read(reinterpret_cast<char*>(want.data()),n);
            check(size_t(oracle.gcount())==n && std::equal(want.begin(),want.end(),p.memory.begin()+pixels),
                  "guest picture does not match source reference");
            ++frames;
        }
    };
    while(auto u=avc?h264->next():mpeg->next()) {
        const auto n=u->bytes.size();check(n && n<pixels-data,"test AU exceeds guest input buffer");
        std::copy(u->bytes.begin(),u->bytes.end(),p.memory.begin()+data);
        p.store(au+4,uint32_t(n));p.store(au+24,0);p.store(au+28,VideoDecoder::supports_user_data()?au_count+1:0);
        auto status=active->decode(p,au);
        if(status==S::Busy) {
            const auto pending=active->pending();check(pending==4,"unexpected pressure before four queued frames");
            check(active->decode(p,UINT32_MAX)==S::Busy && active->pending()==pending,
                  "busy input touched descriptor or changed queue");
            ++busy;collect();consume();status=active->decode(p,au);
        }
        check(status==S::Ok,"could not submit actual guest AU");++au_count;
        std::fill_n(p.memory.begin()+data,n,0xac); // decoder must own any delayed input
    }
    collect();consume();const auto before=frames;
    check(active->end()==S::Ok && active->start()==S::Busy && active->end()==S::Sequence,
          "EOS, pending pictures or duplicate EOS mishandled");
    collect();consume();
    check(frames==au_count && frames==(avc?18:25) && frames>before && busy && done==au_count &&
          out==frames && eos==1 && oracle.peek()==EOF && active->picture(p,fmt,pixels)==S::Empty,
          "lost picture, duplicate notification, spurious PCM or no actual delayed output");
    check(active->start()==S::Ok && active->end()==S::Ok && active->pop_event()==E::SequenceDone &&
          !active->pop_event(),"empty restart retained prior frames/events");
    active.reset();other.reset();module.reset();
    auto unload=nova::resolve_hle("cellSysmodule",0x112a5ee9);p.gpr[3]=0x24+avc;unload(p);
    check(!p.gpr[3] && !native_vdec_module(p,kind),"module remained available after unload");
    std::cout<<(avc?"AVC":"MPEG2")<<" guest-loaded codec: "<<frames<<" exact pictures, "<<busy
             <<" backpressure retries, "<<frames-before<<" drained\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
