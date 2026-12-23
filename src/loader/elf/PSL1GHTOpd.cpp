#include "loader/elf/ELFLoader.hpp"
#include <string_view>

namespace nova {
// Discover unfinalized .opd records only in an already recognized, plain
// PSL1GHT image. Section metadata is optional; a missing or inconsistent
// section never grants authority to reinterpret an ordinary callback pointer.
void discover_psl1ght_opd(Ppu& p,std::span<const uint8_t> image) {
    using U=uint64_t;
    const auto fits=[](U a,U n,U size){return a<=size && n<=size-a;};
    const auto get=[&](U at,unsigned n) {
        U v=0;while(n--)v=(v<<8)|image[at++];return v;
    };
    // load_elf has already validated this header and the program table.
    const U sh=get(40,8),n=get(60,2),str=get(62,2);
    if(!sh || get(58,2)!=64 || !n || n>4096 || !str || str>=n || !fits(sh,64*n,image.size()))return;
    const U ns=sh+64*str,off=get(ns+24,8),len=get(ns+32,8);
    if(get(ns+4,4)!=3 || !len || len>(1u<<20) || !fits(off,len,image.size()))return;
    constexpr char label[]=".opd";
    U selected=0;
    for(U i=1;i<n;++i) {
        const U h=sh+64*i,name=get(h,4);
        if(!fits(name,sizeof(label),len) || std::memcmp(image.data()+off+name,label,sizeof(label)))continue;
        if(selected)return; // ambiguous section names
        selected=h;
    }
    if(!selected)return;
    const U h=selected,flags=get(h+8,8),va=get(h+16,8),pos=get(h+24,8),bytes=get(h+32,8);
    const U align=get(h+48,8),stride=get(h+56,8);
    if(get(h+4,4)!=1 || (flags!=3 && flags!=7) || (align<8 || !std::has_single_bit(align)) ||
       (va%align) || (pos&7) || (stride && stride!=24) || !bytes || bytes%24 || bytes/24>65536 ||
       !fits(va,bytes,UINT32_MAX) || !fits(pos,bytes,image.size()))return;
    const U ph=get(32,8),np=get(56,2);
    bool mapped=false;
    for(U i=0;i<np;++i) {
        U hdr=ph+56*i,base=get(hdr+16,8),file=get(hdr+8,8);
        if(get(hdr,4)==1 && (get(hdr+4,4)&6)==6 && va>=base && pos>=file &&
           va-base==pos-file && fits(va-base,bytes,get(hdr+32,8)))mapped=true;
    }
    if(!mapped)return;
    for(U i=0;i<bytes;i+=24) {
        const U pc=get(pos+i,8),toc=get(pos+i+8,8);
        if(!pc || pc>UINT32_MAX || (pc&3) || toc>UINT32_MAX || (toc&3) ||
           get(pos+i+16,8) || !p.can_fetch(pc))continue;
        // Page rights alone may cover padding at the end of a segment.
        // Require the native entry to be in actual file-backed executable text.
        bool text=false;
        for(U j=0;j<np;++j) {
            U hdr=ph+56*j,base=get(hdr+16,8);
            if(get(hdr,4)==1 && (get(hdr+4,4)&1) && pc>=base && fits(pc-base,4,get(hdr+32,8))){text=true;break;}
        }
        if(text)p.plain_opd.emplace(uint32_t(va+i+16),Ppu::NativeOpd{uint32_t(va+i),uint32_t(pc),uint32_t(toc)});
    }
}
}
