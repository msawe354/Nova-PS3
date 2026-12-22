#include "media/PamfProgram.hpp"
#include "media/PamfDirectory.hpp"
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
PamfDirectory read_pamf_directory(MpegProgramStream::Read& source,uint64_t known_size) {
    std::array<uint8_t,0x88> h;
    take(source,h);
    auto u32=[&](size_t at){return be32(h.data()+at);};
    PamfDirectory result;
    switch(pamf_extent(std::span(h).first<16>(),known_size,result.extent)) {
    case PamfExtentStatus::Type: throw PamfDirectoryError(0x80610504,"unknown PAMF type");
    case PamfExtentStatus::Version: throw PamfDirectoryError(0x80610505,"unknown PAMF version");
    case PamfExtentStatus::Size: throw PamfDirectoryError(0x80610502,"invalid PAMF extent");
    case PamfExtentStatus::Ok: break;
    }
    if(result.extent.offset>16*1024*1024 || !result.extent.bytes)
        throw PamfDirectoryError(0x80610502,"unsupported PAMF 0041 extent");
    // Reject optional header sections not interpreted by this reader.
    if(u32(0x10)||u32(0x14)||u32(0x18)||u32(0x1c))
        throw PamfDirectoryError(0x80610508,"unsupported PAMF header sections");
    const unsigned tracks=h[0x87];
    if((tracks!=1 && tracks!=2) || u32(0x6a)!=tracks || h[0x6f]!=1 || h[0x81]!=1)
        throw PamfDirectoryError(0x80610508,"unsupported PAMF grouping or track count");
    // Each nested size excludes its own BE size word.
    const uint64_t sequence=0x54ULL+u32(0x50),period=0x74ULL+u32(0x70),group=0x86ULL+u32(0x82);
    constexpr size_t track_bytes=48;
    const auto table_end=h.size()+tracks*track_bytes;
    if(sequence>result.extent.offset || period>sequence || group>period || group<table_end)
        throw PamfDirectoryError(0x80610502,"invalid PAMF nested header extent");
    result.count=tracks;
    bool video=false,audio=false;
    for(unsigned i=0;i<tracks;++i) {
        std::array<uint8_t,track_bytes> t;
        take(source,t);
        const uint64_t ep=be32(t.data()+8),count=be32(t.data()+12);
        if(count && (ep<sequence || ep+count*12>result.extent.offset))
            throw PamfDirectoryError(0x80610502,"invalid PAMF entry table extent");
        if(t[0]==2 || t[0]==0x1b) {
            if(video || t[4]<0xe0 || t[4]>0xef) throw PamfDirectoryError(0x80610502,"invalid PAMF video track");
            result.tracks[i]={uint8_t(t[0]==2),uint8_t(t[4]&15)};video=true;
        } else if(t[0]==0x80) {
            // Only the stereo, 48 kHz, 16-bit packing checked against an independent mux.
            if(audio || t[4]!=0xbd || (t[5]&0xf0)!=0x40 || t[18]!=2 || t[19]!=1 || t[20]!=0x40)
                throw PamfDirectoryError(0x80610508,"unsupported PAMF LPCM track");
            result.tracks[i]={3,uint8_t(t[5]&15)};audio=true;
        } else {
            throw PamfDirectoryError(0x80610508,"unsupported PAMF stream coding type");
        }
        std::copy_n(t.begin()+16,32,result.tracks[i].info.begin());
    }
    if(!video) throw PamfDirectoryError(0x80610502,"missing PAMF video track");
    return result;
}
PamfProgram::PamfProgram(MpegProgramStream::Read read,uint64_t file_size):source_(std::move(read)) {
    if(!source_ || !file_size) throw std::invalid_argument("missing PAMF source or extent");
    const auto dir=read_pamf_directory(source_,file_size);
    offset_=dir.extent.offset;size_=dir.extent.bytes;
    for(unsigned i=0;i<dir.count;++i) {
        const auto type=dir.tracks[i].type,ch=dir.tracks[i].channel;
        if(type==3) audio_=uint8_t(0x40|ch);
        else {id_=uint8_t(0xe0|ch);codec_=type==1?Codec::Mpeg2:Codec::Avc;}
    }
    std::array<uint8_t,4096> scratch;
    for(uint64_t n=offset_-dir.bytes_read();n;) {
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
