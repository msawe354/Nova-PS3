// Guest reader for open PAMF 0041, one group, AVC/M2V and optional stereo LPCM.
// State is stored in the guest's 128-byte ABI object, never keyed by a host pointer.
#include "hle/HLEModule.hpp"
#include "hle/media/PamfReaderSupport.hpp"
#include "media/PamfDirectory.hpp"
#include "memory/GuestSpan.hpp"
#include <array>
#include <optional>

namespace nova {
namespace {
using W=GuestSpan<MemoryManager::Write>;
using R=GuestSpan<MemoryManager::Read>;
constexpr uint32_t invalid=0x80610503,unavailable=0x80610508;
using Reader=std::array<uint8_t,128>;
template<class A> uint32_t word(const A& b,size_t pos) {
    return uint32_t(b[pos])<<24|uint32_t(b[pos+1])<<16|uint32_t(b[pos+2])<<8|b[pos+3];
}
template<class A> void put(A& b,size_t pos,uint32_t v) {
    for(unsigned i=0;i<4;++i)b[pos+i]=uint8_t(v>>(24-8*i));
}
void read_guest(const Ppu& p,uint64_t addr,std::span<uint8_t> dest) {
    R r(p,addr,dest.size());size_t pos=0;
    r.read(p,[&](auto part){std::copy(part.begin(),part.end(),dest.begin()+pos);pos+=part.size();});
}
void write_guest(Ppu& p,const W& w,std::span<const uint8_t> src) {
    size_t pos=0;
    w.write(p,[&](auto part){std::copy_n(src.begin()+pos,part.size(),part.begin());pos+=part.size();return true;});
}
media::PamfDirectory directory(Ppu& p,uint64_t base,uint64_t size=0) {
    uint64_t pos=base;
    media::MpegProgramStream::Read read=[&](std::span<uint8_t> out) {
        read_guest(p,pos,out);pos+=out.size();return out.size();
    };
    return media::read_pamf_directory(read,size);
}
uint32_t init(Ppu& p) {
    const auto addr=p.gpr[3],base=p.gpr[4],size=p.gpr[5],flags=p.gpr[6];
    if(flags!=0 && flags!=2) return flags&~3ULL?invalid:unavailable; // no full verification service
    W dst(p,addr,128);
    auto dir=directory(p,base,size);
    // Do not overwrite the live directory with the output reader.
    if(addr<base+dir.bytes_read() && base<addr+128) return invalid;
    Reader r{};
    put(r,16,uint32_t(flags)); // attribute; verification-only fields remain zero
    put(r,36,uint32_t(base));put(r,40,uint32_t(base+0x50));put(r,44,uint32_t(base+0x70));
    put(r,48,uint32_t(base+0x82));put(r,52,uint32_t(base+0x88)); // initially stream 0
    write_guest(p,dst,r);return 0;
}
struct Selection {Reader r;media::PamfDirectory dir;uint32_t index,base;};
Selection selected(Ppu& p,uint64_t addr) {
    Selection s;read_guest(p,addr,s.r);
    s.base=word(s.r,36);s.index=word(s.r,32);
    s.dir=directory(p,s.base);
    if(s.index>=s.dir.count || word(s.r,24) || word(s.r,28) ||
       word(s.r,40)!=s.base+0x50 || word(s.r,44)!=s.base+0x70 ||
       word(s.r,48)!=s.base+0x82 || word(s.r,52)!=s.base+0x88+48*s.index)
        throw std::out_of_range("invalid PAMF reader selection");
    return s;
}
uint32_t select_index(Ppu& p) {
    const auto addr=p.gpr[3];const auto index=uint8_t(p.gpr[4]);
    auto s=selected(p,addr);
    if(index>=s.dir.count)return invalid;
    W idx(p,addr+32,4),ptr(p,addr+52,4);
    std::array<uint8_t,4> value{};
    put(value,0,index);write_guest(p,idx,value);
    put(value,0,s.base+0x88+48*index);write_guest(p,ptr,value);return 0;
}
uint32_t type_channel(Ppu& p) {
    auto s=selected(p,p.gpr[3]);
    const auto type=s.dir.tracks[s.index].type,ch=s.dir.tracks[s.index].channel;
    std::optional<W> a,b;
    if(p.gpr[4])a.emplace(p,p.gpr[4],1);
    if(p.gpr[5])b.emplace(p,p.gpr[5],1);
    if(a)write_guest(p,*a,std::span(&type,1));
    if(b)write_guest(p,*b,std::span(&ch,1));
    return 0;
}
uint32_t reader_filter(Ppu& p) {
    const auto s=selected(p,p.gpr[3]);
    const auto& t=s.dir.tracks[s.index];
    return write_pamf_filter(p,t.type,t.channel,p.gpr[4]);
}
uint32_t stream_info(Ppu& p) {
    const auto s=selected(p,p.gpr[3]);
    const auto& t=s.dir.tracks[s.index];
    const auto& src=t.info;
    const bool avc=t.type==0,lpcm=t.type==3;
    const unsigned length=lpcm?8:avc?32:24;
    if(uint32_t(p.gpr[5])<length)return invalid;
    W target(p,p.gpr[4],length);
    std::array<uint8_t,32> data{};
    auto u16=[&](unsigned at,unsigned value){data[at]=uint8_t(value>>8);data[at+1]=uint8_t(value);};
    if(lpcm) {
        data[3]=src[3]&15; // PS3 enum value, not the number 48000
        data[4]=src[2]&15;
        u16(6,src[4]>>6); // bit-depth enum, not bits per word
    } else {
        const bool signal=src[2]&0x40;
        const unsigned rate=src[2]&15;
        if(avc) {
            data[0]=src[0];data[1]=src[1];data[2]=(src[2]>>7);data[3]=signal;
            data[4]=uint8_t(rate-1);data[5]=src[3];
        } else {
            data[0]=src[0]==0x48?1:src[0]==0x44?3:255;
            data[1]=src[2]>>7;data[2]=signal;data[3]=uint8_t(rate);data[4]=src[3];
        }
        if(src[3]==255) std::copy_n(src.begin()+4,4,data.begin()+6); // extended SAR only
        u16(10,src[9]*16u);u16(12,src[11]*16u);
        std::copy_n(src.begin()+12,avc?8:4,data.begin()+14); // crop units or M2V sample dimensions
        if(signal) {
            const unsigned i=avc?22:18;
            data[i]=src[20]>>5;data[i+1]=(src[20]>>4)&1;
            std::copy_n(src.begin()+21,3,data.begin()+i+2);
        }
        if(avc) {
            data[27]=src[24]>>7;data[28]=(src[24]>>6)&1;
            data[29]=(src[24]>>4)&3;data[30]=src[24]&3;data[31]=src[25];
        }
    }
    // Padding is not an ABI field; preserve it and all bytes beyond the object.
    unsigned i=0;
    target.write(p,[&](auto part) {
        for(auto& b:part) {
            if(avc || (i!=5 && (lpcm || i!=23))) b=data[i];
            ++i;
        }
        return true;
    });
    return 0;
}
template<uint32_t(*op)(Ppu&)> void checked(Ppu& p) {
    try {p.gpr[3]=op(p);}
    catch(const media::PamfDirectoryError& e){p.gpr[3]=e.code;}
    catch(const std::out_of_range&){p.gpr[3]=invalid;}
}
}
HostCall pamf_reader_function(uint32_t nid) {
    switch(nid) {
    case 0x67fd273b:return checked<stream_info>;
    case 0x71df326a:return checked<reader_filter>;
    case 0xb8436ee5:return checked<init>;
    case 0x461534b4:return checked<select_index>;
    case 0x9ab20793:return checked<type_channel>;
    // These return a count/index byte, not an error code. An invalid reader
    // faults rather than inventing a successful empty directory.
    case 0x37f723f7:return [](Ppu& p){p.gpr[3]=selected(p,p.gpr[3]).dir.count;};
    case 0x041cc708:return [](Ppu& p){p.gpr[3]=selected(p,p.gpr[3]).index;};
    default:return nullptr;
    }
}
}
