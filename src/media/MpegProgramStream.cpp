#include "media/MpegProgramStream.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace nova::media {
namespace {
uint64_t timestamp(std::span<const uint8_t,5> b, unsigned prefix) {
    if(b[0]>>4 != prefix || !(b[0]&b[2]&b[4]&1))
        throw std::runtime_error("invalid MPEG PES timestamp");
    return (uint64_t((b[0]>>1)&7)<<30) | (uint64_t(b[1])<<22) |
           (uint64_t(b[2]>>1)<<15) | (uint64_t(b[3])<<7) | (b[4]>>1);
}
}

MpegProgramStream::MpegProgramStream(Read read) : read_(std::move(read)) {
    if(!read_) throw std::invalid_argument("missing MPEG byte source");
}

bool MpegProgramStream::fill(std::span<uint8_t> out,bool eof_allowed) {
    while(!out.empty()) {
        const auto n=read_(out);
        if(n>out.size()) throw std::runtime_error("invalid MPEG source byte count");
        if(!n) {
            if(eof_allowed) return false;
            throw std::runtime_error("truncated MPEG program stream");
        }
        out=out.subspan(n);
        eof_allowed=false;
    }
    return true;
}

void MpegProgramStream::skip(unsigned size) {
    std::array<uint8_t,4096> scratch;
    while(size) {
        const auto n=std::min<unsigned>(size,scratch.size());
        fill(std::span(scratch).first(n));
        size-=n;
    }
}

std::optional<VideoPes> MpegProgramStream::next_video() {return next(false);}
std::optional<MpegPes> MpegProgramStream::next_private1() {return next(true);}

std::optional<MpegPes> MpegProgramStream::next(bool private1) {
    if(done_) return {};
    for(;;) {
        std::array<uint8_t,4> start;
        if(!fill(start,saw_pack_)) break;
        if(start[0] || start[1] || start[2]!=1)
            throw std::runtime_error("invalid MPEG program-stream start code");
        const auto id=start[3];
        if(id==0xba) {
            std::array<uint8_t,10> pack;
            fill(pack);
            if((pack[0]&0xc4)!=0x44 || !(pack[2]&pack[4]&4) ||
               !(pack[5]&1) || (pack[8]&3)!=3)
                throw std::runtime_error("invalid or unsupported MPEG-2 pack header");
            std::array<uint8_t,7> stuffing;
            auto bytes=std::span(stuffing).first(pack[9]&7);
            fill(bytes);
            if(!std::ranges::all_of(bytes,[](auto b){return b==0xff;}))
                throw std::runtime_error("invalid MPEG pack stuffing");
            saw_pack_=true;
            continue;
        }
        if(!saw_pack_) throw std::runtime_error("MPEG stream does not begin with a pack");
        if(id==0xb9) break;
        // No resync by scanning: elementary payload may itself contain start codes.
        if(id<0xbb) throw std::runtime_error("unexpected MPEG program-stream packet");
        if(id==0xf0 || id==0xf1)
            throw std::runtime_error("MPEG conditional access is not supported");

        std::array<uint8_t,2> length;
        fill(length);
        const unsigned size=(unsigned(length[0])<<8)|length[1];
        if(!size || (id==0xbb && size<6))
            throw std::runtime_error("invalid MPEG program-stream packet length");
        if(private1 ? id!=0xbd : (id<0xe0 || id>0xef)) {skip(size);continue;}

        if(size<3) throw std::runtime_error("short MPEG PES header");
        std::array<uint8_t,3> flags;
        fill(flags);
        if((flags[0]&0xc0)!=0x80) throw std::runtime_error("unsupported MPEG PES syntax");
        if(flags[0]&0x30) throw std::runtime_error("scrambled MPEG PES is not supported");
        const auto clocks=flags[1]>>6;
        const unsigned extra=flags[2], required=clocks==3?10:clocks==2?5:0;
        if(clocks==1 || extra<required || extra>size-flags.size())
            throw std::runtime_error("invalid MPEG PES header length or timestamp flags");
        std::array<uint8_t,255> header;
        fill(std::span(header).first(extra));

        MpegPes packet{id,{},{},{}};
        if(clocks>=2) packet.pts=timestamp(std::span(header).first<5>(),clocks);
        if(clocks==3) packet.dts=timestamp(std::span(header).subspan<5,5>(),1);
        packet.bytes.resize(size-flags.size()-extra);
        fill(packet.bytes);
        return packet;
    }
    done_=true;
    return {};
}
}
