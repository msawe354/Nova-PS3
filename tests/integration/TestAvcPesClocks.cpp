#include "media/AvcPesUnits.hpp"
#include "media/PamfProgram.hpp"
#include "media/VideoDecoder.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace nova::media;
using B=std::vector<uint8_t>;
using Time=std::optional<uint64_t>;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
Time value(const std::string& t){return t=="N/A"?Time{}:Time(std::stoull(t));}
void actual(const char* file,const char* au_oracle,const char* frame_oracle) {
    std::ifstream in(file,std::ios::binary|std::ios::ate),units_ref(au_oracle),frames_ref(frame_oracle);
    const auto n=in.tellg();check(n>0 && units_ref && frames_ref,"missing fixture or oracle");in.seekg(0);
    PamfProgram clip([&](std::span<uint8_t> dst){
        in.read(reinterpret_cast<char*>(dst.data()),dst.size());return size_t(in.gcount());
    },uint64_t(n));
    MpegProgramStream ps([&](auto dst){return clip.read(dst);});
    AvcPesUnits units(ps,clip.video_id());
    unsigned aus=0,frames=0,stamped=0;
    VideoDecoder decoder(VideoCodec::AvcAnnexB,[&](Yuv420Picture f) {
        std::string line;
        while(std::getline(frames_ref,line)) if(line.starts_with("pts=")) {
            check(f.pts==value(line.substr(4)),"decoded display-order PTS differs from FFprobe");
            ++frames;return;
        }
        throw std::runtime_error("extra decoded frame");
    });
    while(auto au=units.next()) {
        std::string line,p,d,s;check(bool(std::getline(units_ref,line)),"extra emitted AU");
        std::istringstream input(line);
        check(bool(std::getline(input,p,',')) && bool(std::getline(input,d,',')) && bool(std::getline(input,s,',')),
              "invalid FFprobe AU line");
        check(au->pts==value(p) && au->dts==value(d) && au->bytes.size()==std::stoull(s),"AU timestamps or bytes differ");
        if(au->pts)++stamped;
        ++aus;decoder.push(*au);
    }
    decoder.finish();std::string extra;
    while(std::getline(frames_ref,extra))check(!extra.starts_with("pts="),"missing decoded frame");
    check(!std::getline(units_ref,extra) && aus==18 && frames==18 && stamped && stamped<aus,
          "missing pictures, absent timestamps or valid clock transitions");
    std::cout<<stamped<<"/"<<aus<<" PES clocks and "<<frames<<" display-order timestamps matched FFprobe\n";
}
void clock5(B& out,unsigned kind,uint64_t t) {
    out.insert(out.end(),{uint8_t((kind<<4)|(((t>>30)&7)<<1)|1),uint8_t(t>>22),
        uint8_t(((t>>15)&127)<<1|1),uint8_t(t>>7),uint8_t((t&127)<<1|1)});
}
void pes(B& out,uint8_t id,std::span<const uint8_t> src,Time pts={},Time dts={}) {
    const unsigned extra=dts?10:pts?5:0,n=src.size()+3+extra;
    check(n<65536,"test PES too big");out.insert(out.end(),{0,0,1,id,uint8_t(n>>8),uint8_t(n),
        0x80,uint8_t(dts?0xc0:pts?0x80:0),uint8_t(extra)});
    if(pts) clock5(out,dts?3:2,*pts);
    if(dts)clock5(out,1,*dts);
    out.insert(out.end(),src.begin(),src.end());
}
void synthetic(const char* es,const char* sizes) {
    std::ifstream f(es,std::ios::binary),refs(sizes);B bytes{std::istreambuf_iterator<char>(f),{}};
    std::vector<size_t> offsets;size_t end=0;
    for(std::string line;std::getline(refs,line);)if(line.starts_with("size=")){
        offsets.push_back(end);end+=std::stoull(line.substr(5));
    }
    check(offsets.size()==18 && end==bytes.size(),"bad generated AVC oracle");
    const B pack{0,0,1,0xba,0x44,0,4,0,4,1,0,0,3,0xf8};
    B program=pack;std::array<Time,18> pts{},dts{};
    const auto src=std::span(bytes);size_t pos=0;
    for(unsigned i=0;i<offsets.size();++i) {
        // One AU start straddles two PES packets. A previous AU tail can also
        // precede the first two delimiter bytes in the timestamped packet.
        if(i==5) continue; // two whole AU starts in a PES: only the first gets the clock
        const auto q=offsets[i];const size_t ahead=i==4?offsets[5]+2:q+2;
        if(i%3!=2) {
            pts[i]=i==0?0:i==4?0x1ffffffffULL:100000u+i*3600;
            if(i%2==0)dts[i]=i==0?0:*pts[i]-10;
        }
        pes(program,0xe7,src.subspan(pos,ahead-pos),pts[i],dts[i]);pos=ahead;
        if(i+1<offsets.size() && i!=4) {
            auto next=offsets[i+1]-3;pes(program,0xe7,src.subspan(pos,next-pos));pos=next;
        }
        // Timestamps in another video must never attach to our selected stream.
        pes(program,0xe1,src.first(1),uint64_t(314159));
    }
    pes(program,0xe7,src.subspan(pos));program.insert(program.end(),{0,0,1,0xb9});
    auto consume=[&](const B& prog,bool verify) {
        auto remaining=std::span(prog);
        MpegProgramStream ps([&](std::span<uint8_t> d){auto n=std::min({remaining.size(),d.size(),size_t(3)});
            std::copy_n(remaining.begin(),n,d.begin());remaining=remaining.subspan(n);return n;});
        AvcPesUnits u(ps,0xe7);unsigned i=0;
        while(auto au=u.next()) {
            if(verify) {
                check(i<offsets.size() && au->pts==pts[i] && au->dts==dts[i],"wrong split/shared PES clock");
                const size_t limit=i+1<offsets.size()?offsets[i+1]:end;
                check(std::ranges::equal(au->bytes,src.subspan(offsets[i],limit-offsets[i])),"AVC bytes changed");
            }
            ++i;
        }
        check(!u.next() && (!verify || i==18),"unstable EOF or wrong count");
    };
    consume(program,true);
    B bad=pack;pes(bad,0xe7,src.first(12));pes(bad,0xe7,src.subspan(12,3),uint64_t(0));
    pes(bad,0xe7,src.subspan(15));
    auto rejects=[&](const B& prog,std::string_view reason){
        try {consume(prog,false);}
        catch(const std::runtime_error& e){check(std::string_view(e.what()).contains(reason),"wrong AVC rejection reason");return;}
        throw std::runtime_error("accepted invalid AVC timestamps");
    };
    rejects(bad,"no AU start");
    B empty=pack;pes(empty,0xe7,{},uint64_t(0));rejects(empty,"invalid/dense");
    B dense=pack;const std::array<uint8_t,1> single{0xa5};
    for(unsigned i=0;i<8193;++i)pes(dense,0xe7,single,uint64_t(i));
    rejects(dense,"invalid/dense");

}
}
int main(int argc,char**argv) try {
    if(argc==5 && std::string_view(argv[1])=="--pamf")actual(argv[2],argv[3],argv[4]);
    else if(argc==4 && std::string_view(argv[1])=="--synthetic")synthetic(argv[2],argv[3]);
    else return 2;
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
