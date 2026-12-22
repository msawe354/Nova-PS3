#include "hle/HLEModule.hpp"
#include <array>
#include <fstream>
#include <iostream>
#include <span>
#include <string_view>

namespace {
constexpr uint32_t header_nid=0xca8181c1,extents_nid=0x44f5c9e3;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}
void direct() {
    nova::Ppu p(4*65536);
    auto call=[&](uint32_t nid,uint64_t a,uint64_t size,uint64_t off,uint64_t bytes) {
        auto fn=nova::resolve_hle("cellPamf",nid);
        check(fn!=nullptr,"missing metadata HLE");p.gpr[3]=a;p.gpr[4]=size;p.gpr[5]=off;p.gpr[6]=bytes;
        fn(p);return p.gpr[3];
    };
    check(!nova::resolve_hle("cellPamf",0xd1a40ef4),"unimplemented verify was reported as supported");
    auto system=[&](uint32_t nid) {
        p.gpr[3]=0x12;nova::resolve_hle("cellSysmodule",nid)(p);return p.gpr[3];
    };
    check(!system(0x63ff6ff9) && !system(0x32267a31) && !system(0x96c07adf) &&
          system(0x5a59e258)==0x80012003,"finalizing sysmodules retained explicit PAMF load");
    constexpr uint32_t h=512,dst=8192;
    const auto prefix=[&](uint32_t at,uint32_t a,uint32_t b) {
        p.store(at,0x50414d46);p.store(at+4,0x30303431);p.store(at+8,a);p.store(at+12,b);
    };
    prefix(h,0x200001,0x200002);
    constexpr uint64_t hs=0x100000800ull,ds=0x100001000ull;
    auto wide=[&](uint32_t at) {return (uint64_t(p.load(at))<<32)|p.load(at+4);};
    check(call(extents_nid,h,hs+ds,dst,dst+8)==0 && wide(dst)==hs && wide(dst+8)==ds,"64-bit extents truncated");
    // Unknown caller length, optional null destinations, no read after 16-byte prefix.
    prefix(65536-16,1,25);p.pages.protect(65536,4096,0);
    check(call(extents_nid,65536-16,0,0,dst)==0 && wide(dst)==25*2048 &&
          call(header_nid,65536-16,26*2048,dst,UINT64_MAX)==0 && wide(dst)==2048 &&
          call(extents_nid,65536-16,0,0,0)==0,"bad optional size or outputs");
    const auto before=p.memory;
    auto ticket=p.reservations.reserve(dst,p.memory);
    check(call(extents_nid,h,hs+ds,dst,65536-4)==0x80610503 && p.memory==before && ticket->valid,
        "bad second result wrote part of the first");
    check(call(extents_nid,65536-12,0,dst,0)==0x80610503 && p.memory==before &&
          call(extents_nid,h,UINT64_MAX,dst,0)==0x80610502 && p.memory==before &&
          call(header_nid,0,0,dst,0)==0x80610503,"bad range or mismatch did not fail cleanly");
    p.store(h,0x6e6f7065);check(call(header_nid,h,0,dst,0)==0x80610504,"bad magic accepted");
    p.store(h,0x50414d46);p.store(h+4,0x39393939);
    check(call(header_nid,h,0,dst,0)==0x80610505,"bad version accepted");
    prefix(h,0,1);check(call(extents_nid,h,2048,dst,0)==0x80610502 && wide(dst)==2048,"zero offset accepted");
    prefix(h,2,0);check(call(extents_nid,h,4096,dst,dst+8)==0 && wide(dst)==4096 && !wide(dst+8),
                         "valid zero-payload metadata rejected");
}
// Emit an original small PPU ELF. Its import table is consumed by the normal
// ELF loader. Only the first 16 input bytes, NOT the media payload, enter RAM.
void fixture(const char* filename,const char* own_pam) {
    constexpr unsigned entry=0x100,fail=0x3a0,proc=0x400,imports=0x440,name=0x4a0,
        nids=0x4b0,stubs=0x4b8,code=0x4c0,prefix=0x500,out=0x520,sysmod=0x650;
    nova::Ppu image(2048);
    image.store(0,0x7f454c46);image.store(4,0x02020100);image.store(16,0x00020015);
    image.store(20,1);image.store(28,entry);image.store(36,64);image.store(52,0x00400038);
    image.store(56,0x00020000);image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,image.memory.size());
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);image.store(proc+24,imports);image.store(proc+28,imports+88);
    image.store(imports,0x2c000001);image.store(imports+4,2);image.store(imports+16,name);
    image.store(imports+20,nids);image.store(imports+24,stubs);
    std::memcpy(image.memory.data()+name,"cellPamf",9);
    image.store(nids,header_nid);image.store(nids+4,extents_nid);
    image.store(stubs,code);image.store(stubs+4,code+4);image.store(code,0x4e800020);image.store(code+4,0x4e800020);
    constexpr std::array<uint32_t,3> lifecycle{0x5a59e258,0x32267a31,0x112a5ee9}; // query, load, unload
    image.store(imports+44,0x2c000001);image.store(imports+48,lifecycle.size());
    image.store(imports+60,0x600);image.store(imports+64,0x620);image.store(imports+68,0x630);
    std::memcpy(image.memory.data()+0x600,"cellSysmodule",14);
    for(unsigned i=0;i<lifecycle.size();++i) {
        image.store(0x620+4*i,lifecycle[i]);image.store(0x630+4*i,sysmod+4*i);
        image.store(sysmod+4*i,0x4e800020);
    }
    uint32_t input_size=6144;
    if(own_pam) {
        std::ifstream in(own_pam,std::ios::binary|std::ios::ate);
        const auto len=in.tellg();check(bool(in) && len>=2048 && len<=0x7fffffff,"invalid generated input size");
        input_size=uint32_t(len);in.seekg(0);in.read(reinterpret_cast<char*>(image.memory.data()+prefix),16);
        check(bool(in),"could not read generated prefix");
    } else {
        image.store(prefix,0x50414d46);image.store(prefix+4,0x30303431);
        image.store(prefix+8,1);image.store(prefix+12,2);
    }
    // Independent expected values for the data produced by this fixture or
    // PAMFtool's one-sector test headers; do not derive them from the query.
    unsigned pc=entry;
    auto emit=[&](uint32_t w){image.store(pc,w);pc+=4;};
    auto imm=[&](unsigned r,uint32_t v){emit(0x3c000000|(r<<21)|(v>>16));emit(0x60000000|(r<<21)|(r<<16)|(v&65535));};
    auto bl=[&](unsigned to){emit(0x48000001|((to-pc)&0x03fffffc));};
    auto check_r3=[&](uint32_t want) {
        imm(7,want);emit(0x7c033800);emit(0x40820000|((fail-pc)&0xfffc)); // cmpw r3,r7; bne
    };
    auto check_word=[&](unsigned addr,uint32_t value){emit(0x80600000|addr);check_r3(value);};
    auto args=[&](uint32_t n){imm(3,prefix);imm(4,n);imm(5,out);imm(6,out+8);};
    auto module=[&](unsigned i,uint32_t expected){imm(3,0x12);bl(sysmod+4*i);check_r3(expected);};
    module(0,0x80012003);module(1,0);module(0,0);module(1,0x80012001);
    args(input_size);bl(code+4);check_r3(0);
    check_word(out,0);check_word(out+4,2048);check_word(out+8,0);check_word(out+12,input_size-2048);
    args(input_size+1);bl(code+4);check_r3(0x80610502);check_word(out+12,input_size-2048);
    args(0);imm(5,out+8);bl(code);check_r3(0);check_word(out+12,2048);
    module(2,0);module(0,0x80012003);
    auto quit=[&](uint32_t result){imm(3,result);imm(11,3);emit(0x44000002);};
    quit(42);check(pc<fail,"test ELF exceeds code budget");pc=fail;quit(9);
    std::ofstream f(filename,std::ios::binary);
    f.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());check(bool(f),"ELF write failed");
}
}
int main(int argc,char** argv) try {
    if(argc==1) direct();
    else if((argc==3 || argc==4) && std::string_view(argv[1])=="--fixture")
        fixture(argv[2],argc==4?argv[3]:nullptr);
    else return 2;
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
