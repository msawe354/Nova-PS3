#include "media/PamfProgram.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace nova::media {
namespace {
uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];
}
void take(MpegProgramStream::Read& read,std::span<uint8_t> out) {
    while(!out.empty()) {
        const auto n=read(out);
        if(!n || n>out.size()) throw std::runtime_error("truncated or invalid PAMF header read");
        out=out.subspan(n);
    }
}
}
PamfProgram::PamfProgram(MpegProgramStream::Read read,uint64_t file_size):source_(std::move(read)) {
    if(!source_) throw std::invalid_argument("missing PAMF source");
    constexpr uint32_t sector=2048;
    std::array<uint8_t,0x88> h;
    take(source_,h);
    auto u32=[&](size_t at){return be32(h.data()+at);};
    if(u32(0)!=0x50414d46 || u32(4)!=0x30303431)
        throw std::runtime_error("expected PAMF version 0041");
    offset_=uint64_t(u32(8))*sector;size_=uint64_t(u32(12))*sector;
    if(!offset_ || offset_>16*1024*1024 || !size_ || offset_+size_!=file_size)
        throw std::runtime_error("unsupported PAMF sector extent");
    // Reject optional header sections not interpreted by this reader.
    if(u32(0x10)||u32(0x14)||u32(0x18)||u32(0x1c))
        throw std::runtime_error("unsupported PAMF header sections");
    const unsigned tracks=h[0x87];
    if((tracks!=1 && tracks!=2) || u32(0x6a)!=tracks || h[0x6f]!=1 || h[0x81]!=1)
        throw std::runtime_error("unsupported PAMF grouping or track count");
    // Each nested size excludes its own BE size word.
    const uint64_t sequence=0x54ULL+u32(0x50),period=0x74ULL+u32(0x70),group=0x86ULL+u32(0x82);
    constexpr size_t track_bytes=48;
    const auto table_end=h.size()+tracks*track_bytes;
    if(sequence>offset_ || period>sequence || group>period || group<table_end)
        throw std::runtime_error("invalid PAMF nested header extent");
    for(unsigned i=0;i<tracks;++i) {
        std::array<uint8_t,track_bytes> t;
        take(source_,t);
        const uint64_t ep=be32(t.data()+8),count=be32(t.data()+12);
        if(count && (ep<sequence || ep+count*12>offset_))
            throw std::runtime_error("invalid PAMF entry table extent");
        if(t[0]==2 || t[0]==0x1b) {
            if(id_ || t[4]<0xe0 || t[4]>0xef) throw std::runtime_error("invalid PAMF video track");
            codec_=t[0]==2?Codec::Mpeg2:Codec::Avc;
            id_=t[4];
        } else if(t[0]==0x80) {
            // Only the stereo, 48 kHz, 16-bit packing checked against an independent mux.
            if(audio_ || t[4]!=0xbd || (t[5]&0xf0)!=0x40 || t[18]!=2 || t[19]!=1 || t[20]!=0x40)
                throw std::runtime_error("unsupported PAMF LPCM track");
            audio_=t[5];
        } else {
            throw std::runtime_error("unsupported PAMF stream coding type");
        }
    }
    if(!id_) throw std::runtime_error("missing PAMF video track");
    std::array<uint8_t,4096> scratch;
    for(uint64_t n=offset_-table_end;n;) {
        const auto step=size_t(std::min<uint64_t>(n,scratch.size()));
        take(source_,std::span(scratch).first(step));n-=step;
    }
    left_=size_;
}
std::size_t PamfProgram::read(std::span<uint8_t> out) {
    if(!left_ || out.empty()) return 0;
    out=out.first(size_t(std::min<uint64_t>(left_,out.size())));
    const auto n=source_(out);
    if(!n || n>out.size()) throw std::runtime_error("truncated or invalid PAMF payload read");
    left_-=n;return n;
}
}
