#include "media/Mpeg2AccessUnits.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
using Bytes=std::vector<uint8_t>;
using nova::media::Mpeg2AccessUnits;
using nova::media::MpegProgramStream;
constexpr uint64_t time_a=0x1ffff0001ull,time_b=12345,time_c=0;
constexpr std::array<uint8_t,14> pack={0,0,1,0xba, 0x44,0,4,0,4,1,0,0,7,0xf8};
constexpr std::array<uint8_t,4> end={0,0,1,0xb9};
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}

void append(Bytes& bytes,std::span<const uint8_t> more) {
    bytes.insert(bytes.end(),more.begin(),more.end());
}

void timestamp(Bytes& bytes,unsigned tag,uint64_t time) {
    bytes.insert(bytes.end(),{uint8_t((tag<<4)|((time>>29)&14)|1),uint8_t(time>>22),
        uint8_t(((time>>14)&254)|1),uint8_t(time>>7),uint8_t(((time<<1)&254)|1)});
}

void pes(Bytes& ps,unsigned id,std::span<const uint8_t> payload,
         std::optional<uint64_t> pts={},std::optional<uint64_t> dts={}) {
    const auto clocks=dts?10u:pts?5u:0u;
    const auto size=payload.size()+clocks+3;
    check(size<65536 && (!dts || pts),"invalid test PES");
    ps.insert(ps.end(),{0,0,1,uint8_t(id),uint8_t(size>>8),uint8_t(size),0x80,
                        uint8_t(dts?0xc0:pts?0x80:0),uint8_t(clocks)});
    if(pts) timestamp(ps,dts?3:2,*pts);
    if(dts) timestamp(ps,1,*dts);
    append(ps,payload);
}

MpegProgramStream memory(std::span<const uint8_t> bytes) {
    return MpegProgramStream([bytes](std::span<uint8_t> dst) mutable {
        const auto n=std::min({dst.size(),bytes.size(),std::size_t(5)});
        std::ranges::copy(bytes.first(n),dst.begin());
        bytes=bytes.subspan(n);
        return n;
    });
}

Bytes picture(uint8_t ordinal) {
    return {0,0,1,0,ordinal,0xff,0xff, 0,0,1,1,0x34,ordinal,0x56};
}

void check_splits(unsigned split) {
    const Bytes sequence={0,0,1,0xb3,0xab,0xcd,0xef};
    const Bytes group={0,0,1,0xb8,0xfa,0xfb,0xfc,0xfd};
    const Bytes tail={0,0,1,0xb7};
    Bytes a=sequence;append(a,group);
    const auto header=a.size();
    append(a,picture(1));
    const Bytes b=picture(2),c=picture(3);
    Bytes d=group;append(d,picture(4));append(d,tail);

    Bytes ps(pack.begin(),pack.end());
    // PTS follows the first byte of the picture code, even if no full
    // picture code is present in this PES. The leading headers belong to a.
    auto first=std::span(a).first(header+split);
    pes(ps,0xe2,first,time_a,time_a-90);
    pes(ps,0xe0,picture(99),123,122);
    auto middle=std::span(a).subspan(first.size());
    Bytes rolls(middle.begin(),middle.end());
    append(rolls,b);append(rolls,c);
    append(rolls,std::span(group).first(split));
    // Previous picture's continuation, then b and c in the same PES.
    pes(ps,0xe2,rolls,time_b);
    auto follow=std::span(d).subspan(split);
    const auto n=group.size();
    pes(ps,0xe2,follow.first(n),time_c,time_c);
    pes(ps,0xe2,follow.subspan(n));
    append(ps,end);

    auto input=memory(ps);
    Mpeg2AccessUnits pictures(input,0xe2);
    auto aa=pictures.next(),bb=pictures.next(),cc=pictures.next(),dd=pictures.next();
    check(aa && aa->bytes==a && aa->pts==time_a && aa->dts==time_a-90,"first split picture");
    check(bb && bb->bytes==b && bb->pts==time_b && !bb->dts,"PTS on continuation PES");
    check(cc && cc->bytes==c && !cc->pts && !cc->dts,"timestamp was reused by a second picture");
    check(dd && dd->bytes==d && dd->pts==time_c && dd->dts==time_c,"GOP, zero stamp or sequence end");
    check(!pictures.next() && !pictures.next(),"duplicate last picture");
}

void malformed() {
    auto expect_bad=[](std::span<const uint8_t> bytes,std::string_view reason) {
        Bytes ps(pack.begin(),pack.end());pes(ps,0xe0,bytes);append(ps,end);
        auto input=memory(ps);
        Mpeg2AccessUnits video(input,0xe0);
        try {while(video.next()) {}}
        catch(const std::runtime_error& e) {
            check(std::string_view(e.what()).contains(reason),"wrong MPEG unit error");
            return;
        }
        throw std::runtime_error("incomplete video became an access unit");
    };
    auto bytes=picture(1);
    bytes.resize(7);expect_bad(bytes,"incomplete final");
    append(bytes,picture(2));expect_bad(bytes,"has no slice");
    bytes=picture(1);append(bytes,std::array<uint8_t,3>{0,0,1});expect_bad(bytes,"incomplete final");
    bytes=picture(1);append(bytes,std::array<uint8_t,6>{0,0,1,0xb8,0xaa,0xbb});
    expect_bad(bytes,"incomplete final");
}

void reference(const char* input,const char* sizes,const char* output) {
    std::ifstream in(input,std::ios::binary), expected(sizes);
    std::ofstream raw(output,std::ios::binary);
    check(bool(in) && bool(expected) && bool(raw),"could not open generated comparison files");
    MpegProgramStream source([&](std::span<uint8_t> dst) {
        in.read(reinterpret_cast<char*>(dst.data()),std::min<std::size_t>(dst.size(),127));
        check(!in.bad(),"comparison input failed");
        return std::size_t(in.gcount());
    });
    Mpeg2AccessUnits pictures(source,0xe0);
    std::size_t units=0,bytes=0;
    while(auto frame=pictures.next()) {
        std::size_t length{};
        check(bool(expected>>length) && length==frame->bytes.size(),"FFprobe picture boundary mismatch");
        raw.write(reinterpret_cast<const char*>(frame->bytes.data()),frame->bytes.size());
        ++units;bytes+=frame->bytes.size();
    }
    raw.close();
    expected>>std::ws;
    check(units==25 && expected.eof() && !expected.bad() && bool(raw),
          "missing or extra MPEG-2 pictures in comparison");
    std::cout<<units<<" access units, "<<bytes<<" bytes; all picture boundaries match\n";
}
}

int main(int argc,char** argv) try {
    if(argc==5 && std::string_view(argv[1])=="--reference") reference(argv[2],argv[3],argv[4]);
    else if(argc==1) {
        for(unsigned split:{1,2,3}) check_splits(split);
        malformed();
    } else throw std::runtime_error("expected --reference GENERATED_PS SIZES OUTPUT_ES");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
