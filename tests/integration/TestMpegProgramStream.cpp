#include "core/Emulator.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "media/MpegProgramStream.hpp"
#include "../fixtures/SFO.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
using Bytes=std::vector<uint8_t>;
using nova::media::MpegProgramStream;
using nova::media::VideoPes;
constexpr uint64_t pts=0x1f2a34567ull,dts=0x1f2a12345ull;
constexpr std::array<uint8_t,16> pack={
    0,0,1,0xba, 0x44,0x00,0x04,0x00,0x04,0x01,0x00,0x00,0x07,0xfa, 0xff,0xff
};
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}

void packet(Bytes& stream,unsigned id,std::span<const uint8_t> body) {
    stream.insert(stream.end(),{0,0,1,uint8_t(id),uint8_t(body.size()>>8),uint8_t(body.size())});
    stream.insert(stream.end(),body.begin(),body.end());
}

void stamp(Bytes& body,unsigned prefix,uint64_t time) {
    body.insert(body.end(),{uint8_t((prefix<<4)|((time>>29)&14)|1),uint8_t(time>>22),
        uint8_t(((time>>14)&254)|1),uint8_t(time>>7),uint8_t(((time<<1)&254)|1)});
}

struct Fixture {
    Bytes stream{pack.begin(),pack.end()};
    Bytes payload=Bytes(6096);
    unsigned first_video{}, end_video{};
    Fixture() {
        for(unsigned i=0;i<payload.size();++i) payload[i]=uint8_t(i%251);
        std::ranges::copy(pack,payload.begin()+10); // Fake pack code inside a video payload.
        auto system=std::to_array<uint8_t>({0x80,0x00,0x03,0x00,0x21,0x7f});
        packet(stream,0xbb,system);
        auto audio=std::to_array<uint8_t>({0x80,0,0,1,2,3,4});
        packet(stream,0xc0,audio);
        auto padding=Bytes(4097,0xff);
        packet(stream,0xbe,padding);

        first_video=unsigned(stream.size());
        Bytes dual{0x80,0xc0,12};
        stamp(dual,3,pts);
        stamp(dual,1,dts);
        dual.insert(dual.end(),{0xff,0xff});
        dual.insert(dual.end(),payload.begin(),payload.end());
        packet(stream,0xe2,dual);
        end_video=unsigned(stream.size());

        stream.insert(stream.end(),pack.begin(),pack.end());
        Bytes none{0x80,0,0,0xaa,0xbb,0xcc};
        packet(stream,0xe0,none);
        Bytes one{0x80,0x80,5};
        stamp(one,2,0);
        one.push_back(0x22);
        packet(stream,0xe2,one);
        stream.insert(stream.end(),{0,0,1,0xb9});
    }
    void verify(MpegProgramStream& reader) const {
        auto a=reader.next_video(), b=reader.next_video(), c=reader.next_video();
        check(a && a->stream_id==0xe2 && a->pts==pts && a->dts==dts && a->bytes==payload,
              "first video PES, 33-bit clocks or payload mismatch");
        check(b && b->stream_id==0xe0 && !b->pts && !b->dts && b->bytes==Bytes({0xaa,0xbb,0xcc}),
              "untimestamped video PES mismatch");
        check(c && c->stream_id==0xe2 && c->pts==0 && !c->dts && c->bytes==Bytes({0x22}),
              "zero PTS was lost or changed");
        check(!reader.next_video() && !reader.next_video(),"video packet beyond end");
    }
};

MpegProgramStream bytes_reader(std::span<const uint8_t> bytes,std::size_t chunk) {
    return MpegProgramStream([bytes,chunk](std::span<uint8_t> dst) mutable {
        auto n=std::min({bytes.size(),dst.size(),chunk});
        std::ranges::copy(bytes.first(n),dst.begin());
        bytes=bytes.subspan(n);
        return n;
    });
}

void malformed(const Fixture& f) {
    auto expect_error=[](std::span<const uint8_t> data,std::string_view error) {
        auto reader=bytes_reader(data,3);
        try {while(reader.next_video()) {}}
        catch(const std::runtime_error& e) {
            check(std::string_view(e.what()).contains(error),"wrong MPEG parse error");
            return;
        }
        throw std::runtime_error("accepted malformed or unsupported MPEG stream");
    };
    auto bytes=f.stream;
    expect_error({}, "truncated");
    expect_error(std::span(f.stream).first(2), "truncated");
    expect_error(std::span(f.stream).first(f.first_video+5), "truncated");
    expect_error(std::span(f.stream).first(f.end_video-1), "truncated");
    bytes[3]=0xe0;expect_error(bytes,"begin with a pack");bytes[3]=0xba;
    bytes[4]=0x20;expect_error(bytes,"pack header");bytes[4]=pack[4];
    bytes[14]=0;expect_error(bytes,"stuffing");bytes[14]=0xff;
    const auto i=f.first_video;
    bytes[i+3]=0xf0;expect_error(bytes,"conditional access");bytes[i+3]=0xe2;
    bytes[i+6]=0x90;expect_error(bytes,"scrambled");bytes[i+6]=0x80;
    bytes[i+7]=0x40;expect_error(bytes,"timestamp flags");bytes[i+7]=0xc0;
    bytes[i+8]=9;expect_error(bytes,"header length");bytes[i+8]=12;
    bytes[i+9]&=0xfe;expect_error(bytes,"timestamp");
    bytes=f.stream;bytes[i+8]=255;bytes[i+4]=0;bytes[i+5]=3;
    expect_error(bytes,"header length"); // Do not advance into the next packet.
    bytes[i+5]=0;expect_error(bytes,"packet length");
    auto end=bytes_reader(std::span(f.stream).first(f.end_video),7);
    check(end.next_video().has_value() && !end.next_video(),"packet boundary EOF not recognized");
}

void write_bytes(const std::filesystem::path& file,std::span<const uint8_t> bytes) {
    std::ofstream out(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    out.close();
    check(bool(out),"could not write MPEG fixture");
}

void guest_disc(const Fixture& fixture) {
    const std::filesystem::path root="mpeg-open-disc-fixture";
    const auto game=root/"PS3_GAME";
    std::filesystem::create_directories(game/"USRDIR");
    write_bytes(game/"PARAM.SFO",sample_sfo());
    write_bytes(game/"USRDIR"/"synthetic.ps",fixture.stream);

    nova::Ppu p(65536);
    p.sysutil.disc=std::make_shared<nova::Bdvd>(root);
    constexpr unsigned entry=0x100, status=0x180,count=0x188,fd_out=0x190,path=0x200,buffer=0x400;
    constexpr char guest_path[]="/dev_bdvd/PS3_GAME/USRDIR/synthetic.ps";
    std::memcpy(p.memory.data()+path,guest_path,sizeof(guest_path));
    constexpr unsigned sc=0x44000002;
    p.store(entry+4,sc);p.store(entry+8,0x90600000|status); // stw r3,status(0)
    p.store(entry+12,0x38600000);p.store(entry+16,0x39600003);p.store(entry+20,sc);
    const auto guest=[&](unsigned op,unsigned a,unsigned b=0,unsigned c=0,unsigned d=0) {
        p.pc=entry;
        p.store(entry,0x39600000|op); // li r11,op
        p.store(status,0xfeedbabe);
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;
        check(nova::execute(p,16)==0,"PPC file call did not return");
        return p.load(status);
    };

    check(!guest(801,path,0,fd_out),"PPC could not open the original MPEG fixture");
    const auto fd=p.load(fd_out);
    unsigned read_calls=0;
    MpegProgramStream reader([&](std::span<uint8_t> dst) {
        ++read_calls;
        const auto limit=std::min<std::size_t>(97,dst.size());
        check(!guest(802,fd,buffer,limit,count),"PPC MPEG read failed");
        const auto n=p.load(count+4);
        check(!p.load(count) && n<=limit,"PPC MPEG read returned invalid byte count");
        std::copy_n(p.memory.begin()+buffer,n,dst.begin());
        return n;
    });
    fixture.verify(reader);
    check(read_calls>100,"fixture did not exercise incremental guest reads");
    check(!guest(802,fd,buffer,1,count) && !p.load(count+4),"parser stopped before physical EOF");
    check(!guest(804,fd),"PPC MPEG close failed");
}

void compare_reference(const char* input,const char* expected) {
    std::ifstream in(input,std::ios::binary), ref(expected,std::ios::binary);
    check(bool(in) && bool(ref),"cannot open the generated MPEG reference");
    MpegProgramStream reader([&](std::span<uint8_t> dst) {
        in.read(reinterpret_cast<char*>(dst.data()),std::min<std::size_t>(dst.size(),127));
        check(!in.bad(),"reference input read failed");
        return std::size_t(in.gcount());
    });
    unsigned packets=0,with_pts=0,with_dts=0;
    std::size_t bytes=0;
    while(auto pes=reader.next_video()) {
        check(pes->stream_id==0xe0,"unexpected video stream in reference");
        ++packets;with_pts+=pes->pts.has_value();with_dts+=pes->dts.has_value();
        for(auto b:pes->bytes) check(ref.get()==b,"FFmpeg elementary stream mismatch");
        bytes+=pes->bytes.size();
    }
    check(bytes && packets>1 && with_pts && with_dts &&
          ref.peek()==std::char_traits<char>::eof() && !ref.bad(),"incomplete MPEG reference");
    std::cout<<packets<<" video PES, "<<bytes<<" payload bytes, "
             <<with_pts<<" PTS, "<<with_dts<<" DTS\n";
}
}

int main(int argc,char** argv) try {
    if(argc==4 && std::string_view(argv[1])=="--reference") {
        compare_reference(argv[2],argv[3]);
    } else if(argc==1) {
        const Fixture fixture;
        for(unsigned chunk:{1,2,17,4096}) {
            auto reader=bytes_reader(fixture.stream,chunk);
            fixture.verify(reader);
        }
        malformed(fixture);
        guest_disc(fixture);
    } else throw std::runtime_error("expected --reference GENERATED_PS GENERATED_ES");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
