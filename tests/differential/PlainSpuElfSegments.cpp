#include "hle/HLEModule.hpp"
#include <algorithm>
#include <iostream>
namespace {
using U=uint32_t;
constexpr U base=0x1000,table=0x4000,entry=0x5000,count=0x5004;
constexpr U info_id=0x1ed454ce,segments_id=0xdb6b3250;
void check(bool test,const char* message){if(!test)throw std::runtime_error(message);}
}
int main()try{
    nova::Ppu p(0x10000);
    auto put=[&](U o,U v){p.store(base+o,v);};
    put(0,0x7f454c46);put(4,0x01020100);put(16,0x00020017);put(20,1);
    put(24,0x3010);put(28,52);put(40,0x00340020);put(44,4u<<16);
    auto ph=[&](U i,U ty,U src,U dest,U file,U mem,U flags,U align){
        U a=52+32*i;put(a,ty);put(a+4,src);put(a+8,dest);put(a+16,file);put(a+20,mem);put(a+24,flags);put(a+28,align);
    };
    ph(0,1,0x180,0x3000,32,64,5,16);ph(1,0,0,0,0,0,0,0);
    ph(2,1,0,0x3400,0,16,6,16);ph(3,1,0x2a0,0x5000,13,13,4,16);
    for(U i=0;i<32;i++)p.memory[base+0x180+i]=uint8_t(i*9);
    for(U i=0;i<13;i++)p.memory[base+0x2a0+i]=uint8_t(1+i*13);
    auto call=[&](U id,uint64_t a,uint64_t b,uint64_t elf=base){
        auto handler=nova::resolve_hle("sysPrxForUser",id);check(handler,"missing public SPU ELF export");
        p.gpr[3]=elf;p.gpr[4]=a;p.gpr[5]=b;handler(p);return p.gpr[3];
    };
    check(!call(info_id,entry,count) && p.load(entry)==0x3010 && p.load(count)==4,"entry/segment count mismatch");
    std::fill_n(p.memory.data()+table-4,4*16+8,0x5a);
    check(!call(segments_id,table,8),"extraction failed");
    std::array<U,16> expected={1,0x3000,32,base+0x180,2,0x3020,32,0,2,0x3400,16,0,1,0x5000,13,base+0x2a0};
    for(U i=0;i<expected.size();i++)check(p.load(table+4*i)==expected[i],"guest descriptor mismatch");
    check(p.load(table-4)==0x5a5a5a5a && p.load(table+64)==0x5a5a5a5a,"wrote outside actual descriptors");
    std::array<uint8_t,0x5100> before{};auto snapshot=[&]{std::copy_n(p.memory.begin(),before.size(),before.begin());};
    auto unchanged=[&]{return std::equal(before.begin()+table-4,before.end(),p.memory.begin()+table-4);};
    snapshot();check(call(segments_id,table,3) && unchanged(),"short destination changed");
    check(call(info_id,entry,0x10000) && unchanged(),"unmapped second output caused a partial write");
    check(call(segments_id,0xffe0,4) && unchanged(),"cross-boundary destination accepted");
    for(auto [off,wrong]:std::array<std::pair<U,U>,10>{{
        {0,0},{4,0x02020100},{16,0x00020015},{24,0x3030},{28,0xfffffffc},
        {44,129u<<16},{52+96,4},{52+96+4,0xfffff2a0},{52+96+8,0x40000},{52+96+20,12}}}){
        auto saved=p.load(base+off);put(off,wrong);
        check(call(info_id,entry,count) && call(segments_id,table,4) && unchanged(),"invalid ELF changed outputs");
        put(off,saved);
    }
    check(call(info_id,entry,count,0x100000000ull) && unchanged(),"wrapped guest pointer accepted");
    constexpr U alias=0x30000000;
    p.vm.objects.emplace(8,nova::VirtualAddressSpace::Object{0,0x10000,0x10000,alias,false});
    p.vm.mappings.emplace(alias,8);
    check(!call(info_id,alias+entry,alias+count,alias+base) && p.load(entry)==0x3010,"guest virtual input rejected");
    check(!call(segments_id,alias+table,4,alias+base) && p.load(table+12)==alias+base+0x180 &&
          p.load(table+60)==alias+base+0x2a0,"guest virtual COPY address replaced by host/backing offset");
    p.vm.objects.at(8).read_only=true;snapshot();
    check(call(segments_id,alias+table,4,alias+base) && unchanged(),"read-only guest output changed");
    // A compiler-linked PPU can place its embedded SPU image and its result
    // descriptors in high static PT_LOAD segments, independent of LV2 mapper.
    constexpr U image=0x10001000,out=0x20004000;
    const U read=nova::MemoryManager::Read,write=nova::MemoryManager::Write;
    p.image_ranges.emplace(image,nova::Ppu::ImageRange{image+0x400,base,read});
    p.image_ranges.emplace(out,nova::Ppu::ImageRange{out+64,table,read|write});
    check(!call(info_id,out,out+4,image) && p.load(out)==0x3010 && p.load(out+4)==4,
          "embedded sparse image header or writable result rejected");
    check(!call(segments_id,out,4,image) && p.load(out+12)==image+0x180 && p.load(out+60)==image+0x2a0,
          "sparse COPY descriptors did not preserve virtual source addresses");
    snapshot();
    check(call(info_id,out,image,image) && unchanged(),"read-only second result partially changed first");
    check(call(segments_id,out+4,4,image) && unchanged(),"descriptor array accepted a sparse hole");
    p.image_ranges.at(image).end=image+0x2a8;
    check(call(segments_id,out,4,image) && unchanged(),"truncated sparse COPY source modified outputs");
    std::cout<<"two public ELF imports, guest addresses, partial BSS, bounds and transactional errors verified\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
