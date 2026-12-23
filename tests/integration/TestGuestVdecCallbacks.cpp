#include "../fixtures/AvcSetupFixture.hpp"
#include "hle/media/GuestVdec.hpp"
#include "loader/elf/ELFLoader.hpp"
#include "media/AvcAnnexBUnits.hpp"
#include "media/Mpeg2AccessUnits.hpp"
#include "media/VideoDecoder.hpp"
#include "rsx/RSXContext.hpp"
#include <array>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
using namespace nova;using namespace nova::media;
using B=std::vector<uint8_t>;
constexpr unsigned entry=0x1000,fail=0x5000,cb=0x6000,cbfail=0x6900,type=0x7000,cfg=0x7010,
    closure=0x7030,opd=0x7040,handle=0x7050,fmt=0x7060,aus=0x7070,pics=0x7074,seqdone=0x7078,
    error=0x707c,main_sp=0x7080,worker_sp=0x7084,au_errors=0x7088,last_picture=0x708c,last_decode=0x7090,desc=0x9000,workspace=0x18000,
    payload=0x30000,outputs=0x100000,stride=16384,resource_size=65536;
constexpr unsigned io=0x200000,drawbuf=0x70a0,ctl=0x70a4,display=0x70a8,flipdesc=0x70c0,
    flips=0x70c8,gstubs=0x850,gcallback=0x6a00;
constexpr unsigned sys=0x560,vd=0x5c0,toc=0x7300,context=0x2468;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
struct Asm {
    Ppu& p;unsigned pc;
    void emit(uint32_t w){p.store(pc,w);pc+=4;}
    void imm(unsigned r,uint32_t v){emit(0x3c000000|(r<<21)|(v>>16));emit(0x60000000|(r<<21)|(r<<16)|(v&65535));}
    void lw(unsigned r,unsigned at){emit(0x80000000|(r<<21)|at);}
    void sw(unsigned r,unsigned at){emit(0x90000000|(r<<21)|at);}
    void cmp(unsigned r,unsigned s){emit(0x7c000000|(r<<16)|(s<<11));}
    unsigned placeholder(uint32_t op){const auto at=pc;emit(op);return at;}
    void condpatch(unsigned at,unsigned to){p.store(at,p.load(at)|((to-at)&0xfffc));}
    void jump(unsigned to,bool link=false){emit((link?0x48000001:0x48000000)|((to-pc)&0x03fffffc));}
    void bne(unsigned to){emit(0x40820000|((to-pc)&0xfffc));}
    void expect(unsigned r,uint32_t v,unsigned failure=fail){imm(7,v);cmp(r,7);bne(failure);}
    void syscall(unsigned id){imm(11,id);emit(0x44000002);}
    void quit(unsigned n){imm(3,n);syscall(3);}
    void inc(unsigned at){lw(8,at);emit(0x39080001);sw(8,at);}
};
void lib(Ppu& p,unsigned info,unsigned name,const char* module,unsigned nids,unsigned table,unsigned stubs,
         std::span<const uint32_t> ids) {
    p.store(info,0x2c000001);p.store(info+4,ids.size());p.store(info+16,name);p.store(info+20,nids);p.store(info+24,table);
    std::memcpy(p.memory.data()+name,module,std::strlen(module)+1);
    for(unsigned i=0;i<ids.size();++i){p.store(nids+i*4,ids[i]);p.store(table+i*4,stubs+i*4);p.store(stubs+i*4,0x4e800020);}
}
struct MovieOptions {
    bool show{},discard_one{},uyvy{},hold_until_error{};
    unsigned setup_aus{},mpeg_level=1,slot_bytes{};
};
B make_elf(bool avc,const std::vector<B>& units,MovieOptions options) {
    const auto [show,discard_one,uyvy,hold_until_error,setup_aus,mpeg_level,slot_bytes]=options;
    const unsigned out_stride=slot_bytes?slot_bytes:uyvy?24576:stride;
    const bool hd=!avc && mpeg_level==3;
    size_t input=0;for(auto& u:units)input+=u.size();
    Ppu p(payload+input);p.store(0,0x7f454c46);p.store(4,0x02020100);p.store(16,0x00020015);p.store(20,1);
    p.store(28,entry);p.store(36,64);p.store(52,0x00400038);p.store(56,0x00020000);
    p.store(64,1);p.store(68,7);p.store(100,p.memory.size());p.store(108,show?io+(1u<<20):outputs+out_stride*(units.size()+1));
    p.store(120,0x60000002);p.store(140,0x400);p.store(164,32);p.store(0x400,32);
    p.store(0x404,0x1b434cec);p.store(0x418,0x440);p.store(0x41c,0x440+88+(show?44:0));
    constexpr std::array<uint32_t,2> sm{0x32267a31,0x112a5ee9};
    constexpr std::array<uint32_t,6> ops{0xb6bbcd5d,0xc757c2aa,0x2bf4ddd2,0x824433f0,0x807c861a,0x16698e83};
    lib(p,0x440,0x500,"cellSysmodule",0x520,0x540,sys,sm);lib(p,0x46c,0x510,"libvdec",0x580,0x5a0,vd,ops);
    if(show) {
        constexpr std::array<uint32_t,7> gcm{0x15bae46b,0x4ae8d215,0xa53d12ae,0xa547adde,
                                            0xa41ef7e8,0xe315a0b2,0x21397818};
        lib(p,0x498,0x800,"cellGcmSys",0x810,0x830,gstubs,gcm);
        p.store(flipdesc,gcallback);p.store(flipdesc+4,toc);
    }
    p.store(type,avc?1:0);p.store(type+4,avc?30:mpeg_level);p.store(cfg,workspace);p.store(cfg+4,resource_size);
    p.store(cfg+8,400);p.store(cfg+12,16384);p.store(cfg+16,200);p.store(cfg+20,1);
    p.store(closure,opd);p.store(closure+4,context);p.store(opd,cb);p.store(opd+4,toc);
    p.store(fmt,show?0:uyvy?2:3);p.store(fmt+4,1);p.store(fmt+8,0xff000000);
    unsigned at=payload;
    for(unsigned i=0;i<units.size();++i) {
        auto d=desc+40*i;p.store(d,at);p.store(d+4,units[i].size());
        p.store(d+8,UINT32_MAX);p.store(d+12,UINT32_MAX); // PTS absent
        p.store(d+16,3600u*i);p.store(d+20,1); // 33-bit guest DTS, coded order
        p.store(d+28,VideoDecoder::supports_user_data()?i+1:0);
        std::copy(units[i].begin(),units[i].end(),p.memory.begin()+at);at+=units[i].size();
    }
    Asm a{p,entry};
    if(show)a.imm(1,0x15000); // direct-entry ELF's main PPU callback stack
    a.sw(1,main_sp);
    auto gcm=[&](unsigned n){a.jump(gstubs+4*n,true);};
    if(show) {
        a.imm(3,0x10);a.jump(sys,true);a.expect(3,0);
        a.imm(3,drawbuf);a.imm(4,65536);a.imm(5,1u<<20);a.imm(6,io);gcm(0);a.expect(3,0);
        a.imm(3,1);gcm(1);a.expect(3,0);
        for(unsigned id=0;id<2;++id) {
            const unsigned w=hd?1280:avc?128:98,h=hd?720:avc?72:66;
            a.imm(3,id);a.imm(4,id*(hd?(4u<<20):65536));a.imm(5,w*4);a.imm(6,w);a.imm(7,h);gcm(2);a.expect(3,0);
        }
        gcm(3);a.sw(3,ctl);a.imm(3,flipdesc);gcm(4);a.expect(3,0);
        a.imm(3,display);gcm(5);a.expect(3,0);
    }
    auto open=[&](unsigned out){a.imm(3,type);a.imm(4,cfg);a.imm(5,closure);a.imm(6,out);a.jump(vd,true);};
    auto hcall=[&](unsigned index){a.lw(3,handle);a.jump(vd+4*index,true);};
    auto wait=[&](unsigned addr,unsigned target){
        auto loop=a.pc;a.lw(3,error);a.expect(3,0);a.lw(3,addr);a.imm(7,target);a.cmp(3,7);
        auto ready=a.placeholder(0x41820000);a.imm(3,200);a.syscall(141);a.jump(loop);a.condpatch(ready,a.pc);
    };
    a.imm(3,0x24+avc);a.jump(sys,true);a.expect(3,0);
    open(0);a.expect(3,0x80610101);open(workspace);a.expect(3,0x80610101);
    a.imm(3,0);a.sw(3,closure);open(handle);a.expect(3,0x80610101);
    a.imm(3,opd);a.sw(3,closure);a.imm(3,7);a.sw(3,cfg+4);open(handle);a.expect(3,0x80610101);
    a.imm(3,resource_size);a.sw(3,cfg+4);a.lw(3,handle);a.expect(3,0);
    open(handle);a.expect(3,0);open(handle+4);a.expect(3,0x80610101);
    a.imm(3,0x24+avc);a.jump(sys+4,true);a.expect(3,0x800120ff); // no unload while in use
    hcall(1);a.expect(3,0);hcall(1);a.expect(3,0x80610102);hcall(5);a.expect(3,0x80610103);
    a.imm(4,fmt);a.imm(5,outputs);hcall(4);a.expect(3,0x80610104);
    a.imm(4,fmt);a.imm(5,0);hcall(4);a.expect(3,0x80610104);
    a.imm(4,1);a.imm(5,desc);hcall(2);a.expect(3,0x80610101);
    a.imm(4,0);a.imm(5,desc+1);hcall(2);a.expect(3,0x80610101);
    const unsigned good_aus=unsigned(units.size())-hold_until_error;
    for(unsigned i=0;i<good_aus;++i) {
        a.imm(4,0);a.imm(5,desc+40*i);hcall(2);if(slot_bytes)a.sw(3,last_decode);a.expect(3,0);
        // Queue a burst before the producer waits for the guest callback worker.
        if(i<setup_aus || i%3==2 || i+1==good_aus)wait(aus,i+1);
        if(i<setup_aus) {
            a.lw(3,pics);a.expect(3,0);a.imm(4,fmt);a.imm(5,outputs);hcall(4);a.expect(3,0x80610104);
        }
    }
    if(hold_until_error) {
        // PICOUT has announced pictures; the guest has not asked for any yet.
        a.imm(4,0);a.imm(5,desc+40*good_aus);hcall(2);a.expect(3,0x80610105);
        wait(au_errors,1);
        a.imm(4,0);a.imm(5,desc);hcall(2);a.expect(3,0x80610102);
        hcall(3);a.expect(3,0x80610102);hcall(1);a.expect(3,0x80610102);
        a.imm(4,fmt);a.imm(5,outputs+4);hcall(4);a.sw(3,last_picture);a.expect(3,0x80610101);
        a.imm(21,0);
        auto drain=a.pc;a.lw(7,pics);a.cmp(21,7);auto drained=a.placeholder(0x41820000);
        a.emit(0x1d150000|out_stride); // mulli r8,r21,out_stride
        a.imm(7,outputs);a.emit(0x7ca83a14);a.imm(4,fmt);hcall(4);a.expect(3,0);
        a.emit(0x3ab50001);a.jump(drain);a.condpatch(drained,a.pc);
        a.imm(4,fmt);a.imm(5,outputs);hcall(4);a.expect(3,0x80610102);
        a.lw(3,aus);a.expect(3,good_aus);a.lw(3,seqdone);a.expect(3,0);
    } else {
        hcall(3);a.expect(3,0);wait(seqdone,1);a.lw(3,pics);a.expect(3,units.size()-setup_aus);
    }
    // Wait for the last callback to return and park before close.
    const auto retry=a.pc;hcall(5);a.imm(7,0);a.cmp(3,7);
    auto closed=a.placeholder(0x41820000);a.expect(3,0x80610103);a.imm(3,200);a.syscall(141);a.jump(retry);
    a.condpatch(closed,a.pc);hcall(1);a.expect(3,0x80610101); // stale handle cannot restart
    a.imm(3,0x24+avc);a.jump(sys+4,true);a.expect(3,0);a.quit(42);
    check(a.pc<fail,"guest program overlaps exit path");a.pc=fail;a.quit(9);
    a.pc=cb;a.emit(0x7fc802a6); // mflr r30
    a.expect(2,toc,cbfail);a.expect(6,context,cbfail);if(!hold_until_error)a.expect(5,0,cbfail);
    a.lw(7,handle);a.cmp(3,7);a.bne(cbfail);
    a.lw(7,main_sp);a.cmp(1,7);auto same=a.placeholder(0x41820000);a.condpatch(same,cbfail);
    a.lw(7,worker_sp);a.emit(0x2c070000);auto first=a.placeholder(0x41820000);
    a.cmp(1,7);a.bne(cbfail);a.condpatch(first,a.pc);a.sw(1,worker_sp);
    auto ret=[&](){a.emit(0x7fc803a6);a.emit(0x4e800020);};
    if(hold_until_error) {
        a.emit(0x2c040003);auto normal=a.placeholder(0x40820000);
        a.expect(5,0x80610105,cbfail);a.inc(au_errors);ret();
        a.condpatch(normal,a.pc);a.expect(5,0,cbfail);
    }
    std::array<unsigned,3> br{};
    for(unsigned k=0;k<3;++k){a.emit(0x2c040000|k);br[k]=a.placeholder(0x41820000);}
    a.jump(cbfail);
    a.condpatch(br[0],a.pc);a.inc(aus);ret();
    a.condpatch(br[1],a.pc);
    if(hold_until_error){a.inc(pics);ret();}
    a.imm(4,fmt);a.imm(5,outputs+4);hcall(4);a.expect(3,0x80610101,cbfail);
    if(show) {
        // The guest decoder writes ARGB straight to alternating registered local buffers.
        a.lw(8,pics);a.emit(0x71090001); // andi. r9,r8,1
        a.emit(hd?0x5528b012:0x5528801e); // slwi r8,r9,22 (HD) or 16 (SD)
        a.lw(7,display);a.emit(0x7ca83a14);a.imm(4,fmt);hcall(4);a.expect(3,0,cbfail);
        a.lw(8,pics);a.emit(0x71040001);a.lw(3,drawbuf);gcm(6);a.expect(3,0,cbfail);
        a.lw(8,pics);a.emit(0x39080001);a.sw(8,pics);
        a.emit(0x1d080008); // next FIFO PUT offset = 8 * accepted flips
        a.lw(7,ctl);a.emit(0x91070000); // stw r8,0(r7)
        auto poll=a.pc;a.lw(8,pics);a.lw(7,flips);a.cmp(8,7);
        auto ack=a.placeholder(0x41820000);a.imm(3,200);a.syscall(141);a.jump(poll);
        a.condpatch(ack,a.pc);
    } else {
        if(discard_one) {
            // Drop one actual decoded picture. A malformed format must not dequeue it.
            a.lw(8,pics);a.imm(7,1);a.cmp(8,7);auto normal=a.placeholder(0x40820000);
            a.imm(4,0);a.imm(5,0);hcall(4);a.expect(3,0x80610101,cbfail);
            a.imm(4,fmt+1);a.imm(5,0);hcall(4);a.expect(3,0x80610101,cbfail);
            a.imm(4,fmt);a.imm(5,0);hcall(4);a.expect(3,0,cbfail);a.inc(pics);ret();
            a.condpatch(normal,a.pc);
        }
        a.lw(8,pics);
        if(out_stride<=32767)a.emit(0x1d080000|out_stride); // mulli r8,r8,out_stride
        else {a.imm(9,out_stride);a.emit(0x7d0849d6);} // mullw r8,r8,r9
        a.imm(7,outputs);a.emit(0x7ca83a14); // add r5,r8,r7
        a.imm(4,fmt);hcall(4);a.expect(3,0,cbfail);a.inc(pics);
    }
    ret();
    a.condpatch(br[2],a.pc);a.inc(seqdone);ret();
    check(a.pc<cbfail,"callback overlaps failure path");a.pc=cbfail;a.imm(3,1);a.sw(3,error);ret();
    if(show){a.pc=gcallback;a.inc(flips);a.emit(0x4e800020);}
    return p.memory;
}
}
int main(int argc,char** argv) try {
    check(argc>=4 && argc<=6,"expected codec, generated input, YUV, optional ARGB and ELF output");
    const bool show=argc>=5;
    const std::string_view codec=argv[1];
    const bool uyvy=codec=="avc-uyvy" || codec=="mpeg-uyvy",avc=codec=="avc" || codec=="avc-uyvy";
    check(!uyvy || !show,"UYVY compares a packed guest output, not a scanout");
    const size_t out_stride=uyvy?24576:stride;
    std::ifstream in(argv[2],std::ios::binary),ref(argv[3],std::ios::binary);
    check(in && ref,"cannot open generated codec input");
    auto read=[&](std::span<uint8_t> dst){in.read(reinterpret_cast<char*>(dst.data()),dst.size());return size_t(in.gcount());};
    std::vector<B> units;
    if(avc){AvcAnnexBUnits a(read);while(auto u=a.next())units.push_back(std::move(u->bytes));}
    else {MpegProgramStream ps(read);Mpeg2AccessUnits a(ps,0xe0);while(auto u=a.next())units.push_back(std::move(u->bytes));}
    if(codec=="mpeg-high") {
        check(units.size()==6 && (!show || argc==6),"expected six 720p MPEG-2 AUs and optional ARGB + ELF path");
        constexpr unsigned bytes=1280*720*3/2,slot=bytes+128;
        HybridModuleManager m;auto g=load_elf(make_elf(false,units,{.mpeg_level=3,.slot_bytes=slot}),&m);
        // The same stream has B pictures, so no callback may infer output order from input.
        for(unsigned i=0;i<units.size();++i)g.memory[outputs+i*slot+bytes]=0xda;
        const auto code=execute(g,4000000,&m);
        if(code!=42)std::cerr<<"MPEG-2 MP@HL: exit="<<code<<" handle="<<g.load(handle)
            <<" AU="<<g.load(aus)<<" PICOUT="<<g.load(pics)<<"\n";
        check(code==42 && g.load(aus)==6 && g.load(pics)==6 && g.load(seqdone)==1 && !g.load(error),
              "guest could not open and decode MPEG-2 Main Profile @ High Level");
        for(unsigned i=0;i<units.size();++i){
            B want(bytes);ref.read(reinterpret_cast<char*>(want.data()),bytes);
            check(ref.gcount()==bytes && std::equal(want.begin(),want.end(),g.memory.begin()+outputs+i*slot) &&
                  g.memory[outputs+i*slot+bytes]==0xda,"wrong 720p frame bytes or guest overrun");
        }
        check(ref.peek()==EOF,"extra 720p oracle output");
        HybridModuleManager mm;auto low=load_elf(make_elf(false,units,{.mpeg_level=1,.slot_bytes=slot}),&mm);
        low.memory[outputs]=0xad;
        check(execute(low,4000000,&mm)==9 && low.load(handle)!=0 && low.load(last_decode)==0x80610105 &&
              low.load(pics)==0 && low.memory[outputs]==0xad,"main-level handle emitted an HD frame");
        HybridModuleManager um;auto unknown=load_elf(make_elf(false,units,{.mpeg_level=255,.slot_bytes=slot}),&um);
        check(execute(unknown,4000000,&um)==9 && !unknown.load(handle) && !unknown.load(pics),
              "unrecognized MPEG-2 configuration was accepted");
        if(show) {
            // Guest writes each real ARGB frame to alternating 4 MiB local buffers.
            auto program=make_elf(false,units,{.show=true,.mpeg_level=3,.slot_bytes=slot});
            HybridModuleManager gm;auto screen=load_elf(program,&gm);
            std::ifstream colors(argv[4],std::ios::binary);check(bool(colors),"missing HD ARGB oracle");
            unsigned presented=0;
            screen.sysutil.present_frame=[&](std::span<const uint8_t> image,uint32_t w,uint32_t h) {
                check(w==1280 && h==720 && image.size()==size_t(w)*h*4,"wrong HD video buffer geometry");
                B want(image.size());colors.read(reinterpret_cast<char*>(want.data()),want.size());
                check(size_t(colors.gcount())==want.size() && std::equal(want.begin(),want.end(),image.begin()),
                      "HD video presenter differs from independent ARGB reference");++presented;
            };
            const auto rc=execute(screen,4000000,&gm);
            check(rc==42 && screen.load(flips)==6 && screen.load(pics)==6 && screen.load(seqdone)==1 &&
                  presented==6 && colors.peek()==EOF,"guest did not present all six HD video buffers");
            std::ofstream file(argv[5],std::ios::binary);
            file.write(reinterpret_cast<const char*>(program.data()),program.size());check(bool(file.flush()),"could not save HD movie ELF");
            std::cout<<"Six guest 720p flips: 22118400 exact presented ARGB bytes\n";
        }
        std::cout<<"MPEG-2 MP@HL: six 1280x720 guest pictures, "<<6*bytes<<" exact YUV bytes\n";return 0;
    }
    check(units.size()==(avc?18:25),"unexpected encoded fixture length");
    B generated;
    if(avc && show) {
        // The CLI movie tests now boot an ELF with a separate SPS/PPS command.
        auto parts=avc_test::split_setup(units.front());
        auto packets=units;packets.front()=std::move(parts.picture);
        packets.insert(packets.begin(),std::move(parts.setup));
        generated=make_elf(true,packets,{.show=true,.setup_aus=1});
    } else generated=make_elf(avc,units,{.show=show,.uyvy=uyvy});
    HybridModuleManager mods;auto cpu=load_elf(generated,&mods);
    std::ifstream argb;unsigned displayed=0;
    if(show) {
        argb.open(argv[4],std::ios::binary);check(bool(argb),"missing independent ARGB reference");
        cpu.sysutil.present_frame=[&](std::span<const uint8_t> image,uint32_t w,uint32_t h) {
            check(w==(avc?128:98) && h==(avc?72:66) && image.size()==size_t(w)*h*4,"wrong scanout dimensions");
            B want(image.size());argb.read(reinterpret_cast<char*>(want.data()),want.size());
            check(size_t(argb.gcount())==want.size() && std::equal(want.begin(),want.end(),image.begin()),
                  "presented pixels differ from original reference");
            ++displayed;
        };
    }
    if(uyvy) {
        const size_t bytes=(avc?128*72:98*66)*2;
        for(unsigned i=0;i<units.size();++i)cpu.memory[outputs+i*out_stride+bytes]=0xd7;
    }
    const auto rc=execute(cpu,4000000,&mods);
    if(rc!=42)std::cerr<<"guest rc="<<rc<<" aus="<<cpu.load(aus)<<" pics="<<cpu.load(pics)<<" end="<<cpu.load(seqdone)<<" error="<<cpu.load(error)<<"\n";
    check(rc==42 && cpu.load(worker_sp)!=cpu.load(main_sp),"guest decoder/callback did not complete");
    const size_t n=(avc?128*72:98*66)*(uyvy?4:3)/2;
    if(!show)for(unsigned i=0;i<units.size();++i) {
        B want(n);ref.read(reinterpret_cast<char*>(want.data()),n);
        check(size_t(ref.gcount())==n && std::equal(want.begin(),want.end(),cpu.memory.begin()+outputs+i*out_stride),
              "guest callback GetPicture bytes mismatch");
        if(uyvy)check(cpu.memory[outputs+i*out_stride+n]==0xd7,"packed output overran final complete pixel pair");
    }
    if(show) {
        const auto& ctx=cpu.sysutil.gcm.context;
        check(ctx && !ctx->has_draw && !ctx->draw_since_flip && cpu.load(flips)==units.size() &&
              ctx->front==(units.size()-1)%2 && displayed==units.size() && argb.peek()==EOF,
              "guest flip advanced but movie did not reach presenter");
    } else {
        check(ref.peek()==EOF,"extra YUV reference");
        HybridModuleManager drop_mods;auto drop=load_elf(make_elf(avc,units,{.discard_one=true,.uyvy=uyvy}),&drop_mods);
        const B header(drop.memory.begin(),drop.memory.begin()+256);
        std::fill_n(drop.memory.begin()+outputs+out_stride,n,0xa5);
        check(execute(drop,4000000,&drop_mods)==42 && drop.load(aus)==units.size() &&
            drop.load(pics)==units.size() && drop.load(seqdone)==1 && drop.load(error)==0,
            "NULL GetPicture did not consume exactly one real frame");
        check(std::equal(header.begin(),header.end(),drop.memory.begin()),"discard wrote guest address zero");
        ref.clear();ref.seekg(0);
        for(unsigned i=0;i<units.size();++i) {
            B want(n);ref.read(reinterpret_cast<char*>(want.data()),n);
            if(i==1)std::fill(want.begin(),want.end(),0xa5);
            check(size_t(ref.gcount())==n && std::equal(want.begin(),want.end(),drop.memory.begin()+outputs+i*out_stride),
                  "discard wrote output, lost subsequent frames, or changed their order");
        }
    }
    if(avc && !show && !uyvy) {
        // Submit four real AUs, hold their announced pictures, then a truncated
        // IDR slice. A later bad AU must not revoke an earlier valid PICOUT.
        std::vector<B> partial(units.begin(),units.begin()+4);partial.push_back({0,0,1,0x65});
        HybridModuleManager fm;auto f=load_elf(make_elf(true,partial,{.hold_until_error=true}),&fm);
        std::fill_n(f.memory.begin()+outputs,4*stride,0xa5);
        const auto fault_rc=execute(f,4000000,&fm);const auto ready=f.load(pics);
        if(fault_rc!=42)std::cerr<<"late AU: exit="<<fault_rc<<" au_done="<<f.load(aus)
            <<" pic_out="<<ready<<" errors="<<f.load(au_errors)<<" get_bad_dst=0x"<<std::hex
            <<f.load(last_picture)<<std::dec<<" callback_failure="<<f.load(error)<<"\n";
        check(fault_rc==42 && ready>0 && ready<4 && f.load(aus)==4 && f.load(au_errors)==1 &&
              !f.load(error) && !f.load(seqdone) && !f.sysutil.video[1],"announced AVC pictures lost after AU error");
        ref.clear();ref.seekg(0);
        for(unsigned i=0;i<4;++i){
            B want(stride,0xa5);
            if(i<ready){ref.read(reinterpret_cast<char*>(want.data()),n);check(size_t(ref.gcount())==n,"missing AVC oracle frame");}
            check(std::equal(want.begin(),want.end(),f.memory.begin()+outputs+i*stride),
                  "decoded output changed, exceeded bounds or appeared after failed AU");
        }
        std::cout<<"Late AVC AU error: "<<ready<<" earlier PICOUT frames recovered, "<<ready*n<<" exact bytes\n";
        auto parts=avc_test::split_setup(units.front());
        for(unsigned mode:{0u,1u,2u}) {
            const bool setup_only=mode==0;
            std::vector<B> packets=mode==2?std::vector<B>{parts.sps,parts.pps}:std::vector<B>{parts.setup};
            const auto headers=unsigned(packets.size());
            if(!setup_only){
                packets.push_back(parts.picture);packets.insert(packets.end(),units.begin()+1,units.end());
            }
            HybridModuleManager m;auto g=load_elf(make_elf(true,packets,{.setup_aus=headers}),&m);
            const unsigned count=setup_only?0:units.size();
            check(execute(g,4000000,&m)==42 && g.load(aus)==packets.size() &&
                  g.load(seqdone)==1 && g.load(pics)==count && g.load(error)==0,
                  "standalone AVC parameter sets failed to bootstrap guest decode");
            ref.clear();ref.seekg(0);
            for(unsigned i=0;i<count;++i) {
                B want(n);ref.read(reinterpret_cast<char*>(want.data()),n);
                check(size_t(ref.gcount())==n && std::equal(want.begin(),want.end(),g.memory.begin()+outputs+i*stride),
                      "standalone AVC setup lost a frame or changed its samples");
            }
        }
        std::cout<<"AVC bootstrap: standalone SPS+PPS or two guest submissions: 18 exact YUV frames; setup-only: zero pictures\n";
    }
    check(!cpu.sysutil.video[avc],"guest module not unloaded");
    for(uint32_t nid:{0xb6bbcd5du,0xc757c2aau,0x2bf4ddd2u,0x824433f0u,0x807c861au,0x16698e83u}) {
        auto fn=resolve_hle("libvdec",nid);
        check(fn && fn==resolve_hle("cellVdec",nid),"native and legacy library names must agree");
    }
    for(auto libname:{"libvdec","cellVdec"})
        for(uint32_t nid:{0xff6f6ebeu,0xc982a84au,0x0053e2d8u,0x17c702b9u,0x12345678u})
            check(!resolve_hle(libname,nid),"unimplemented decoder export was claimed");
    std::cout<<(avc?"AVC":"MPEG2")<<": original PPU ELF, actual VDEC imports/callbacks, "
             <<units.size()<<" pictures and "<<(show?displayed*size_t(avc?128*72:98*66)*4:units.size()*n)
             <<(show?" exact presented ARGB bytes\n":uyvy?" exact packed guest UYVY bytes\n":" exact guest YUV bytes\n");
    if(argc==6) {
        std::ofstream elf(argv[5],std::ios::binary);elf.write(reinterpret_cast<const char*>(generated.data()),generated.size());
        check(bool(elf.flush()),"could not write original open movie ELF");
    }
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
