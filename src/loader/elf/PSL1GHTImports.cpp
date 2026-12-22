#include "loader/elf/PSL1GHTImports.hpp"
#include <algorithm>
#include <array>
#include <string_view>

namespace nova {
std::map<uint32_t,unsigned> psl1ght_import_counts(std::span<const uint8_t> image,
                                                  const Ppu& cpu,uint32_t param) {
    using U=uint64_t;
    auto bad=[] {throw std::runtime_error("invalid PSL1GHT import layout");};
    auto fits=[](U at,U n,U extent) {return at<=extent && n<=extent-at;};
    auto field=[&](U at,unsigned n) {
        if(!fits(at,n,image.size())) bad();
        U out=0;
        while(n--) out=(out<<8)|image[at++];
        return out;
    };
    auto begin=U(cpu.load(U(param)+24)),end=U(cpu.load(U(param)+28));
    if(begin==end) return {};
    if(begin>end || (begin|end)&3 || (end-begin)%44 || (end-begin)/44>256) bad();
    bool unfinished=false;
    for(U pos=begin;pos<end;pos+=44) {
        if(cpu.load(pos)!=0x2c000001 || cpu.load(pos+8) || cpu.load(pos+12)) bad();
        if(!(cpu.load(pos+4)&0xffff)) unfinished=true;
    }
    if(!unfinished) return {}; // counts already present: use normal import reader
    const U sh=field(40,8),n=field(60,2),str=field(62,2);
    if(!sh || field(58,2)!=64 || !n || n>4096 || !str || str>=n || !fits(sh,n*64,image.size())) bad();
    const U hstr=sh+64*str,noff=field(hstr+24,8),nlen=field(hstr+32,8);
    if(field(hstr+4,4)!=3 || !nlen || nlen>(1<<20) || !fits(noff,nlen,image.size())) bad();
    struct Section {
        U va{},len{};
        bool has(U at,U n) const {return at>=va && at-va<=len && n<=len-(at-va);}
    };
    constexpr std::array<std::string_view,4> names{".lib.stub",".rodata.sceFNID",".data.sceFStub",".sceStub.text"};
    constexpr std::array<unsigned,4> rights{4,4,6,5};
    std::array<Section,4> sections{};
    const U ph=field(32,8),np=field(56,2);
    for(U i=0;i<n;i++) {
        const U h=sh+64*i,k=field(h,4);
        if(k>=nlen) bad();
        const char* first=reinterpret_cast<const char*>(image.data()+noff+k);
        auto bound=std::min<U>(nlen-k,64);
        auto term=std::find(first,first+bound,'\0');
        if(term==first+bound) continue; // not one of the exact short names
        const auto it=std::ranges::find(names,std::string_view(first,term));
        if(it==names.end()) continue;
        size_t index=it-names.begin();
        const U va=field(h+16,8),off=field(h+24,8),len=field(h+32,8);
        if(sections[index].len || field(h+4,4)!=1 || !(field(h+8,8)&2) ||
           !len || (va|len)&3 || !fits(va,len,UINT32_MAX) || !fits(off,len,image.size())) bad();
        // Treat section labels as hints, never authority for actual access:
        // verify exact file bytes and required rights in the same PT_LOAD.
        bool mapped=false;
        for(U j=0;j<np;j++) {
            U h=ph+j*56;
            if(field(h,4)!=1 || (field(h+4,4)&rights[index])!=rights[index]) continue;
            U base=field(h+16,8),file=field(h+8,8);
            if(va>=base && off>=file && va-base==off-file && fits(va-base,len,field(h+32,8))) mapped=true;
        }
        if(!mapped) bad();
        sections[index]={va,len};
    }
    const auto& [records,ids,slots,code]=sections;
    if(records.va!=begin || records.len!=end-begin || !ids.len || ids.len!=slots.len || ids.len>4*8192 || !code.len) bad();
    for(size_t i=0;i<sections.size();++i) for(size_t j=0;j<i;++j)
        if(sections[i].va<sections[j].va+sections[j].len && sections[j].va<sections[i].va+sections[i].len) bad();

    struct Run {U record,id,slot;};
    std::vector<Run> runs;
    std::vector<U> id_starts,slot_starts;
    for(U pos=begin;pos<end;pos+=44) {
        U id=cpu.load(pos+20),slot=cpu.load(pos+24);
        if((id|slot)&3 || !ids.has(id,4) || !slots.has(slot,4)) bad();
        runs.push_back({pos,id,slot});
        id_starts.push_back(id); slot_starts.push_back(slot);
    }
    auto prepare=[&](auto& v,const Section& s) {
        std::ranges::sort(v);
        if(v.front()!=s.va || std::adjacent_find(v.begin(),v.end())!=v.end()) bad();
        v.push_back(s.va+s.len);
    };
    prepare(id_starts,ids); prepare(slot_starts,slots);
    std::map<uint32_t,unsigned> counts;
    for(auto [pos,id,slot]:runs) {
        U bytes=*std::upper_bound(id_starts.begin(),id_starts.end(),id)-id;
        if(bytes!=*std::upper_bound(slot_starts.begin(),slot_starts.end(),slot)-slot) bad();
        auto count=unsigned(bytes/4),stated=cpu.load(pos+4)&0xffff;
        if(stated && stated!=count) bad();
        for(U i=0;i<bytes;i+=4) {
            U target=cpu.load(slot+i);
            if((target&3) || !code.has(target,4) || !cpu.can_fetch(target)) bad();
        }
        counts.emplace(uint32_t(pos),count);
    }
    return counts;
}
}
