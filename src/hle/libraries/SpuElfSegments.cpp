#include "hle/HLEModule.hpp"
#include "memory/GuestBufferRange.hpp"
#include <bit>
#include <vector>

namespace nova {
namespace {
using U=uint32_t;using Addr=uint64_t;
constexpr U invalid=0x80010002,fault=0x8001000d,ls_size=256*1024;
struct Segment {U kind,local,size,arg;};
struct Image {U entry{};std::vector<Segment> segments;};
U parse(Ppu& p,Addr base,Image& image) {
    if(!guest_buffer_range(p,base,52,MemoryManager::Read))return fault;
    auto at=[&](U off){return p.read_word(base+off,MemoryManager::Read);};
    if(at(0)!=0x7f454c46 || at(4)>>8!=0x010201 || at(16)!=0x00020017 ||
       at(20)!=1 || at(40)!=0x00340020)return invalid;
    image.entry=at(24);
    const auto ph=at(28),count=at(44)>>16;
    if(image.entry>ls_size-4 || (image.entry&3) || ph<52 || !count || count>128)return invalid;
    if(!guest_buffer_range(p,base+ph,32*count,MemoryManager::Read))return fault;
    bool executable=false;
    for(U i=0;i<count;i++){
        const Addr off=base+ph+32*i;
        auto get=[&](U pos){return p.read_word(off+pos,MemoryManager::Read);};
        if(!get(0))continue; // PT_NULL
        if(get(0)!=1)return invalid; // no guessed metadata/overlay descriptors
        const U src=get(4),local=get(8),files=get(16),mem=get(20),flags=get(24),align=get(28);
        if(files>mem || local>ls_size || mem>ls_size-local ||
           (align>1 && (!std::has_single_bit(align) || ((local^src)&(align-1)))))return invalid;
        if(files){
            if(!guest_buffer_range(p,base+src,files,MemoryManager::Read))return fault;
            image.segments.push_back({1,local,files,U(base+src)});
            if((flags&1) && image.entry>=local && image.entry+4<=local+files)executable=true;
        }
        if(mem>files)image.segments.push_back({2,local+files,mem-files,0});
    }
    return executable?0:invalid;
}
template<bool Info> void extract(Ppu& p){
    Image image;
    auto rc=parse(p,p.gpr[3],image);
    const Addr a=p.gpr[4],b=p.gpr[5];
    if(!rc){
        if constexpr(Info){
            if((a&3) || (b&3) || !guest_buffer_range(p,a,4,MemoryManager::Write) || !guest_buffer_range(p,b,4,MemoryManager::Write))rc=fault;
            else {p.store(a,image.entry);p.store(b,U(image.segments.size()));}
        }else{
            if(b>UINT32_MAX || b<image.segments.size())rc=invalid;
            else if((a&3) || !guest_buffer_range(p,a,16*image.segments.size(),MemoryManager::Write))rc=fault;
            else{
                Addr out=a;
                for(auto& seg:image.segments){
                    p.store(out,seg.kind);p.store(out+4,seg.local);p.store(out+8,seg.size);p.store(out+12,seg.arg);out+=16;
                }
            }
        }
    }
    p.gpr[3]=rc;
}
}
HostCall plain_spu_elf_function(U nid){
    if(nid==0x1ed454ce)return extract<true>;
    if(nid==0xdb6b3250)return extract<false>;
    return nullptr;
}
}
