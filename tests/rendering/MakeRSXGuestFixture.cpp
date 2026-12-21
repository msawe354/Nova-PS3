#include "cpu/ppu/PPU.hpp"
#include <bit>
#include <fstream>
#include <iostream>
#include <span>
#include <string_view>

namespace {
constexpr unsigned io=1u<<20,width=128,height=72,pitch=4*width;
constexpr unsigned vertex_data=0xe000,fragment_local=0x20000;
constexpr unsigned color_background=0xff102030,red=0xffff0000,green=0xff00ff00;
constexpr unsigned entry=0x100,fail=0x700,callback=0x800,done=0x900,desc=0x904,
    config=0x910,fp_seed=0x940,callback_desc=0x980,put_table=0x2000;

enum class Cadence { Cooperative, Padded, Immediate };

void make_guest(const char* file,Cadence cadence) {
    const bool paced=cadence!=Cadence::Immediate;
    constexpr unsigned proc=0xb00,imports=0xb40,module_stub=0xd00,gcm_stubs=0xd10;
    constexpr std::array gcm_ids={0x15bae46bu,0x4ae8d215u,0xa53d12aeu,0xa547addeu,
                                  0xa41ef7e8u,0xe315a0b2u};
    const unsigned frames=paced?360:8;
    nova::Ppu image(io+vertex_data+64);
    image.store(0,0x7f454c46);image.store(4,0x02020100);
    image.store(16,0x00020015);image.store(20,1);image.store(28,entry);
    image.store(36,64);image.store(52,0x00400038);image.store(56,0x00020000);
    image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,2*io);
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);
    image.store(proc+24,imports);image.store(proc+28,imports+88);
    const auto library=[&](unsigned off,unsigned name,std::string_view module,unsigned nidtable,
                           unsigned stubtable,unsigned stub,std::span<const unsigned> ids) {
        image.store(off,0x2c000001);image.store(off+4,ids.size());
        image.store(off+16,name);image.store(off+20,nidtable);image.store(off+24,stubtable);
        std::memcpy(image.memory.data()+name,module.data(),module.size());
        for(unsigned i=0;i<ids.size();++i) {
            image.store(nidtable+4*i,ids[i]);image.store(stubtable+4*i,stub+4*i);
            image.store(stub+4*i,0x4e800020);
        }
    };
    constexpr std::array module_nid={0x32267a31u};
    library(imports,0xbc0,"cellSysmodule",0xbe0,0xc20,module_stub,module_nid);
    library(imports+44,0xbd0,"cellGcmSys",0xbe4,0xc24,gcm_stubs,gcm_ids);

    // A position-only MOV and a fragment MOV from one immediate color, using
    // NOVA's checked-in minimal shader encodings. No game shaders or assets.
    constexpr std::array fp={(1u<<24)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|2,
                              0u,0u,0u,0u,0u,0x3f800000u};
    for(unsigned i=0;i<fp.size();++i) image.store(fp_seed+4*i,std::rotl(fp[i],16));
    constexpr std::array<std::array<float,4>,3> positions={{{-.85f,-.85f,0,1},
                                                            {.85f,-.85f,0,1},{0,.85f,0,1}}};
    for(unsigned i=0;i<positions.size();++i) for(unsigned j=0;j<4;++j)
        image.store(io+vertex_data+i*16+j*4,std::bit_cast<uint32_t>(positions[i][j]));

    unsigned fifo=0;
    const auto word=[&](uint32_t w) {image.store(io+fifo,w);fifo+=4;};
    const auto method=[&](uint32_t id,std::initializer_list<uint32_t> args) {
        word(uint32_t(args.size()<<18)|id);
        for(auto arg:args) word(arg);
    };
    constexpr unsigned src=(0x1b<<8)|2;
    method(0xb80,{(1u<<30)|(63<<15),(1u<<22)|(src>>9),(src&511)<<23,(15u<<13)|1});
    method(0x8e4,{fragment_local|1});method(0x1d60,{0x40});
    method(0x200,{width<<16,height<<16,0x108,pitch,0});
    method(0x220,{1});method(0x324,{0x01010101});
    method(0x8c0,{width<<16,height<<16});
    constexpr auto hw=std::bit_cast<uint32_t>(float(width)/2), hh=std::bit_cast<uint32_t>(float(height)/2);
    method(0xa20,{hw,hh});method(0xa30,{hw,hh,0x3f800000});
    method(0x1680,{vertex_data|0x80000000u});method(0x1740,{0x1042});
    for(unsigned i=0;i<frames;++i) {
        if(!(i&1)) {
            method(0x1d90,{color_background});method(0x1d94,{0xf0});
            method(0x1808,{5});method(0x1814,{0x02000000});method(0x1808,{0});
        }
        method(0xe920,{0}); // Driver flip on the primary head.
        image.store(put_table+i*4,fifo);
    }
    if(fifo>=vertex_data) throw std::runtime_error("guest FIFO overlaps its vertices");

    auto pc=entry;
    const auto emit=[&](uint32_t w) {image.store(pc,w);pc+=4;};
    const auto li=[&](unsigned r,unsigned v) {emit(0x38000000|(r<<21)|v);};
    const auto u32=[&](unsigned r,uint32_t v) {
        // ori/oris on zero avoids extending a color or local address as signed.
        li(r,0);emit(0x64000000|(r<<21)|(r<<16)|(v>>16));
        emit(0x60000000|(r<<21)|(r<<16)|(v&65535));
    };
    const auto lwz=[&](unsigned d,unsigned a,unsigned off) {emit(0x80000000|(d<<21)|(a<<16)|off);};
    const auto stw=[&](unsigned s,unsigned a,unsigned off) {emit(0x90000000|(s<<21)|(a<<16)|off);};
    const auto addi=[&](unsigned d,unsigned a,unsigned value) {emit(0x38000000|(d<<21)|(a<<16)|value);};
    const auto andi=[&](unsigned s,unsigned d,unsigned mask) {emit(0x70000000|(s<<21)|(d<<16)|mask);};
    const auto cmpi=[&](unsigned a,unsigned value) {emit(0x2c000000|(a<<16)|value);};
    const auto cmp=[&](unsigned a,unsigned b) {emit(0x7c000000|(a<<16)|(b<<11));};
    const auto mftb=[&](unsigned reg) {emit(0x7c0002e6|(reg<<21)|(12<<16)|(8<<11));};
    const auto jump=[&](unsigned dest,bool link=false) {emit(0x48000000|((dest-pc)&0x03fffffc)|link);};
    const auto branch=[&](uint32_t opcode,unsigned dest) {emit(opcode|((dest-pc)&0xfffc));};
    const auto hole=[&](uint32_t opcode) {auto at=pc;emit(opcode);return at;};
    const auto patch=[&](unsigned at,unsigned dest) {image.store(at,image.load(at)|((dest-at)&0xfffc));};
    const auto hle=[&](unsigned i) {jump(gcm_stubs+4*i,true);};
    const auto ok=[&]() {cmpi(3,0);branch(0x40820000,fail);};
    const auto syscall=[&](unsigned nr) {li(11,nr);emit(0x44000002);};
    li(1,0x7000); // Direct-entry ELF: provide a mapped, aligned callback stack.
    li(30,10);li(3,0x10);jump(module_stub,true);ok();
    li(30,11);li(3,desc);u32(4,65536);u32(5,io);u32(6,io);hle(0);ok();
    li(30,12);li(3,paced?2:1);hle(1);ok();
    li(30,13);li(3,0);li(4,0);li(5,pitch);li(6,width);li(7,height);hle(2);ok();
    li(30,14);hle(3);emit(0x7c741b78); // mr r20,r3: FIFO control register
    li(30,15);li(3,callback_desc);hle(4);ok();
    li(30,16);li(3,config);hle(5);ok();
    lwz(23,0,config);emit(0x3f170002); // addis r24,r23,2: fragment local address
    for(unsigned i=0;i<fp.size();++i) {lwz(8,0,fp_seed+4*i);stw(8,24,4*i);}

    li(25,0);li(22,put_table);u32(27,color_background);
    if(paced) u32(17,318800); // 4 ms at 79.8 MHz, with 5 us clock-quantization tolerance.
    const auto frame=pc;
    andi(25,8,1);
    const auto no_draw=hole(0x40820000);
    andi(25,8,2);
    const auto green_path=hole(0x40820000);
    li(8,0x3f80);stw(8,24,16);li(8,0);stw(8,24,20);u32(26,red);
    const auto skip_green=pc;emit(0x48000000);
    patch(green_path,pc);
    li(8,0);stw(8,24,16);li(8,0x3f80);stw(8,24,20);u32(26,green);
    image.store(skip_green,0x48000000|((pc-skip_green)&0x03fffffc));
    patch(no_draw,pc);
    // Publish one ordinary guest FIFO region, then wait for the flip handler.
    li(8,0);stw(8,0,done);lwz(8,22,0);stw(8,20,0);addi(22,22,4);
    const auto wait=pc;
    lwz(9,0,done);cmpi(9,0);
    const auto finished=hole(0x40820000);
    if(paced) {
        li(30,19);mftb(14);li(3,4000);syscall(141);ok();mftb(15);
        emit(0x7dee7850); // subf r15,r14,r15
        emit(0x7c2f8800); // cmpd r15,r17
        branch(0x41800000,fail); // blt: the timer returned early or time moved backwards
    }
    if(cadence!=Cadence::Cooperative) {
        li(8,512);emit(0x7d0903a6); // mtctr r8
        branch(0x42000000,pc);       // bdnz self: one full runtime poll interval
    }
    jump(wait);
    patch(finished,pc);
    li(30,20);lwz(9,0,done);cmpi(9,1);branch(0x40820000,fail);
    // Distinct pixels prove the RSX draw reached memory; a flip-only round
    // must retain the previous color and the clear color outside the triangle.
    li(30,17);lwz(8,23,(height/2)*pitch+4*(width/2));cmp(8,26);branch(0x40820000,fail);
    li(30,18);lwz(8,23,0);cmp(8,27);branch(0x40820000,fail);
    addi(25,25,1);cmpi(25,frames);branch(0x40820000,frame);
    li(3,42);syscall(3);
    if(pc>=fail) throw std::runtime_error("guest code overlaps its failure handler");
    pc=fail;emit(0x7fc3f378);syscall(3); // mr r3,r30
    pc=callback;lwz(8,0,done);addi(8,8,1);stw(8,0,done);emit(0x4e800020);
    image.store(callback_desc,callback);

    std::ofstream out(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());
    if(!out) throw std::runtime_error("could not write open RSX ELF");
}
}
int main() try {
    make_guest("rsx-paced-fixture.elf",Cadence::Cooperative);
    make_guest("rsx-padded-fixture.elf",Cadence::Padded);
    make_guest("rsx-immediate-fixture.elf",Cadence::Immediate);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
