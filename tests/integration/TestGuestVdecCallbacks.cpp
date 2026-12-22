#include "hle/media/GuestVdec.hpp"
#include "loader/elf/ELFLoader.hpp"
#include "media/AvcAnnexBUnits.hpp"
#include "media/Mpeg2AccessUnits.hpp"
#include "media/VideoDecoder.hpp"
#include "rsx/RSXContext.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "audio/AudioSink.hpp"
#include "../fixtures/SFO.hpp"
#include <filesystem>
#include <array>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
using namespace nova;using namespace nova::media;
using B=std::vector<uint8_t>;
constexpr unsigned entry=0x1000,fail=0x5000,cb=0x6000,cbfail=0x6900,type=0x7000,cfg=0x7010,
    closure=0x7030,opd=0x7040,handle=0x7050,fmt=0x7060,aus=0x7070,pics=0x7074,seqdone=0x7078,
    error=0x707c,main_sp=0x7080,worker_sp=0x7084,desc=0x9000,workspace=0x18000,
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
constexpr unsigned mount_entry=0xb000, mount_count=0x7190, mount_path=0x7500;
B make_elf(bool avc,const std::vector<B>& units,bool show,std::span<const uint8_t> player={}) {
    const bool mounted=!player.empty();
    check(!mounted || (show && avc && units.empty() && player.size()<=0x3000),"invalid disc player");
    size_t input=0;for(auto& u:units)input+=u.size();
    Ppu p(mounted?mount_entry+player.size():payload+input);p.store(0,0x7f454c46);p.store(4,0x02020100);p.store(16,0x00020015);p.store(20,1);
    p.store(28,mounted?mount_entry:entry);p.store(36,64);p.store(52,0x00400038);p.store(56,0x00020000);
    p.store(64,1);p.store(68,7);p.store(100,p.memory.size());p.store(108,mounted?0x400000:show?io+(1u<<20):outputs+stride*(units.size()+1));
    p.store(120,0x60000002);p.store(140,0x400);p.store(164,32);p.store(0x400,32);
    const unsigned base=mounted?0x200:0x440;
    p.store(0x404,0x1b434cec);p.store(0x418,base);p.store(0x41c,base+88+(show?44:0)+(mounted?88:0));
    constexpr std::array<uint32_t,2> sm{0x32267a31,0x112a5ee9};
    constexpr std::array<uint32_t,6> ops{0xb6bbcd5d,0xc757c2aa,0x2bf4ddd2,0x824433f0,0x807c861a,0x16698e83};
    lib(p,base,0x500,"cellSysmodule",0x520,0x540,sys,sm);lib(p,base+44,0x510,"cellVdec",0x580,0x5a0,vd,ops);
    if(show) {
        constexpr std::array<uint32_t,7> gcm{0x15bae46b,0x4ae8d215,0xa53d12ae,0xa547adde,
                                            0xa41ef7e8,0xe315a0b2,0x21397818};
        lib(p,base+88,0x800,"cellGcmSys",0x810,0x830,gstubs,gcm);
        p.store(flipdesc,gcallback);p.store(flipdesc+4,toc);
    }
    if(mounted) {
        constexpr std::array<uint32_t,6> ids{0xb8436ee5,0x37f723f7,0x461534b4,0x9ab20793,0x71df326a,0x44f5c9e3};
        lib(p,base+132,0x8d0,"cellPamf",0x8e0,0x900,0x920,ids);
        constexpr std::array<uint32_t,10> audio{0x0b168f92,0xcd7bc431,0x74a66af0,0x04af134e,0x377e0cd9,
                                               0x89be28f2,0x5b1e2c73,0xff3626fd,0x4129fe2d,0xca5ac370};
        lib(p,base+176,0xa00,"cellAudio",0xa10,0xa40,0xa80,audio);
        constexpr char file[]="/dev_bdvd/PS3_GAME/USRDIR/open.pam";
        std::memcpy(p.memory.data()+mount_path,file,sizeof(file));
        std::copy(player.begin(),player.end(),p.memory.begin()+mount_entry);
    }
    p.store(type,avc?1:0);p.store(type+4,avc?30:1);p.store(cfg,workspace);p.store(cfg+4,resource_size);
    p.store(cfg+8,400);p.store(cfg+12,16384);p.store(cfg+16,200);p.store(cfg+20,1);
    p.store(closure,opd);p.store(closure+4,context);p.store(opd,cb);p.store(opd+4,toc);
    p.store(fmt,show?0:3);p.store(fmt+4,1);p.store(fmt+8,0xff000000);
    unsigned at=payload;
    for(unsigned i=0;i<units.size();++i) {
        auto d=desc+40*i;p.store(d,at);p.store(d+4,units[i].size());
        for(unsigned k:{8u,12u,16u,20u})p.store(d+k,UINT32_MAX);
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
            const unsigned w=avc?128:98,h=avc?72:66;
            a.imm(3,id);a.imm(4,id*65536);a.imm(5,w*4);a.imm(6,w);a.imm(7,h);gcm(2);a.expect(3,0);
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
    a.imm(4,1);a.imm(5,desc);hcall(2);a.expect(3,0x80610101);
    a.imm(4,0);a.imm(5,desc+1);hcall(2);a.expect(3,0x80610101);
    if(mounted) {
        // Descriptors and count were written by the guest, not the fixture builder.
        a.imm(21,0);a.imm(22,desc);
        const auto next=a.pc;a.imm(4,0);a.emit(0x7ec5b378); // mr r5,r22
        hcall(2);a.expect(3,0);
        a.emit(0x3ab50001); // addi r21,r21,1
        const auto poll=a.pc;a.lw(3,error);a.expect(3,0);a.lw(3,aus);a.cmp(3,21);
        auto ready=a.placeholder(0x41820000);a.imm(3,200);a.syscall(141);a.jump(poll);
        a.condpatch(ready,a.pc);a.emit(0x3ad60028);a.lw(3,mount_count);a.cmp(21,3);a.bne(next);
    } else for(unsigned i=0;i<units.size();++i) {
        a.imm(4,0);a.imm(5,desc+40*i);hcall(2);a.expect(3,0);
        wait(aus,i+1);
    }
    hcall(3);a.expect(3,0);wait(seqdone,1);a.lw(3,pics);
    if(mounted){a.lw(7,mount_count);a.cmp(3,7);a.bne(fail);}else a.expect(3,units.size());
    // SEQDONE was observed, but let the callback return and park before close.
    const auto retry=a.pc;hcall(5);a.imm(7,0);a.cmp(3,7);
    auto closed=a.placeholder(0x41820000);a.expect(3,0x80610103);a.imm(3,200);a.syscall(141);a.jump(retry);
    a.condpatch(closed,a.pc);hcall(1);a.expect(3,0x80610101); // stale handle cannot restart
    if(mounted)a.jump(mount_entry+8,true); // drain and close guest audio port
    a.imm(3,0x24+avc);a.jump(sys+4,true);a.expect(3,0);a.quit(42);
    check(a.pc<fail,"guest program overlaps exit path");a.pc=fail;a.quit(9);
    a.pc=cb;a.emit(0x7fc802a6); // mflr r30
    a.expect(2,toc,cbfail);a.expect(6,context,cbfail);a.expect(5,0,cbfail);
    a.lw(7,handle);a.cmp(3,7);a.bne(cbfail);
    a.lw(7,main_sp);a.cmp(1,7);auto same=a.placeholder(0x41820000);a.condpatch(same,cbfail);
    a.lw(7,worker_sp);a.emit(0x2c070000);auto first=a.placeholder(0x41820000);
    a.cmp(1,7);a.bne(cbfail);a.condpatch(first,a.pc);a.sw(1,worker_sp);
    std::array<unsigned,3> br{};
    for(unsigned k=0;k<3;++k){a.emit(0x2c040000|k);br[k]=a.placeholder(0x41820000);}
    a.jump(cbfail);
    auto ret=[&](){a.emit(0x7fc803a6);a.emit(0x4e800020);};
    a.condpatch(br[0],a.pc);a.inc(aus);ret();
    a.condpatch(br[1],a.pc);a.imm(4,fmt);a.imm(5,outputs+4);hcall(4);a.expect(3,0x80610101,cbfail);
    if(show) {
        // The guest decoder writes ARGB straight to alternating registered local buffers.
        a.lw(8,pics);a.emit(0x71090001); // andi. r9,r8,1
        a.emit(0x5528801e); // slwi r8,r9,16
        a.lw(7,display);a.emit(0x7ca83a14);a.imm(4,fmt);hcall(4);a.expect(3,0,cbfail);
        if(mounted)a.jump(mount_entry+4,true); // present against the audio read cursor
        a.lw(8,pics);a.emit(0x71040001);a.lw(3,drawbuf);gcm(6);a.expect(3,0,cbfail);
        a.lw(8,pics);a.emit(0x39080001);a.sw(8,pics);
        a.emit(0x1d080008); // next FIFO PUT offset = 8 * accepted flips
        a.lw(7,ctl);a.emit(0x91070000); // stw r8,0(r7)
        auto poll=a.pc;a.lw(8,pics);a.lw(7,flips);a.cmp(8,7);
        auto ack=a.placeholder(0x41820000);a.imm(3,200);a.syscall(141);a.jump(poll);
        a.condpatch(ack,a.pc);
    } else {
        a.lw(8,pics);a.emit(0x1d084000); // mulli r8,r8,16384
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
    if(argc==4 && std::string_view(argv[1])=="--verify-sdl-movie") {
        std::ifstream device(argv[2],std::ios::binary),wav(argv[3],std::ios::binary);
        check(device && wav,"missing SDL capture or reference");
        StereoBlock block;std::array<uint8_t,sizeof(block)> want;unsigned count=0,idle=0;
        while(device.read(reinterpret_cast<char*>(block.data()),sizeof(block))) {
            if(std::all_of(block.begin(),block.end(),[](int16_t x){return !x;})) {
                check(++idle<8192,"unbounded idle SDL recording");continue;
            }
            check(bool(wav.read(reinterpret_cast<char*>(want.data()),want.size())),"extra device block");
            for(size_t i=0;i<block.size();++i)
                check(uint16_t(block[i])==(uint16_t(want[2*i])|(uint16_t(want[2*i+1])<<8)),"wrong SDL block or sample");
            ++count;
        }
        check(device.eof() && !device.gcount() && count==135 && wav.peek()==EOF,
              "missing tail of guest film on SDL output");
        std::cout<<"SDL disk backend: all 135 non-silent movie blocks in order, including final block\n";
        return 0;
    }
    if(argc==7 && std::string_view(argv[1])=="--disc-player") {
        // Only a newly assembled player is embedded. The PAMF is a separate disc
        // file; only guest LV2 reads expose it to the emulator. Pixels are an
        // external assertion in the presenter, never injected into guest RAM.
        auto readfile=[](const std::filesystem::path& path){
            std::ifstream in(path,std::ios::binary);check(bool(in),"missing fixture input");
            return B(std::istreambuf_iterator<char>(in),{});
        };
        auto write=[](const std::filesystem::path& path,const B& bytes) {
            std::ofstream out(path,std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());check(bool(out.flush()),"fixture write");
        };
        auto player=readfile(argv[2]);check(!player.empty(),"empty assembled player");
        const auto generated=make_elf(true,{},true,player);
        auto root=std::filesystem::path(argv[6]),game=root/"PS3_GAME",usr=game/"USRDIR";
        std::filesystem::create_directories(usr);write(usr/"EBOOT.BIN",generated);write(game/"PARAM.SFO",sample_sfo());
        std::filesystem::copy_file(argv[3],usr/"open.pam",std::filesystem::copy_options::overwrite_existing);
        auto ref=readfile(argv[4]);const auto audio_ref=readfile(argv[5]);
        struct Capture final : AudioSink {
            std::vector<int16_t> samples;
            void submit(const StereoBlock& block) override {samples.insert(samples.end(),block.begin(),block.end());}
        };
        auto verify=[&](bool playable,unsigned selected_index) {
            size_t shown=0,max_late=0;
            HybridModuleManager mods;auto cpu=load_elf(generated,&mods);cpu.sysutil.disc=std::make_shared<Bdvd>(root);
            auto sink=std::make_shared<Capture>();cpu.sysutil.audio.sink=sink;
            cpu.sysutil.present_frame=[&](std::span<const uint8_t> image,uint32_t w,uint32_t h){
                check(w==128 && h==72 && image.size()==w*h*4 && shown+image.size()<=ref.size(),"wrong disc movie frame");
                check(std::equal(image.begin(),image.end(),ref.begin()+shown),"disc movie pixels differ");
                const size_t want=(shown/image.size())*1920,heard=sink->samples.size()/2;
                check(heard>=want,"guest flip is ahead of the audio cursor");
                max_late=std::max(max_late,heard-want);
                shown+=image.size();
            };
            auto rc=execute(cpu,5000000,&mods);
            if(!playable) {
                check(rc==9 && !shown && !cpu.load(aus) && !cpu.load(flips) && sink->samples.empty(),"unselected bytes reached the screen");
                return;
            }
            check(rc==42 && shown==18*128*72*4 && shown==ref.size() &&
                  cpu.load(aus)==18 && cpu.load(pics)==18 && cpu.load(flips)==18 &&
                  cpu.load(0x7400+32)==selected_index,"disc player did not deliver all 18 pictures from its selection");
            check(audio_ref.size()==138240 && sink->samples.size()*2>=audio_ref.size(),"truncated audio output");
            check(!cpu.sysutil.audio.initialized && !cpu.sysutil.audio.loaded && !cpu.event_queues.has_audio_subscribers(),
                  "guest movie left audio resources active");
            for(size_t i=0;i<audio_ref.size()/2;++i)
                check(uint16_t(sink->samples[i])==(uint16_t(audio_ref[i*2])|(uint16_t(audio_ref[i*2+1])<<8)),
                      "guest mixer PCM differs from the original stereo WAV");
            check(std::all_of(sink->samples.begin()+audio_ref.size()/2,sink->samples.end(),[](int16_t x){return !x;}),
                  "non-silent samples after the end");
            std::cout<<"34560 stereo sample pairs from guest cellAudio; mounted two-track PAMF: AVC index "<<selected_index<<", 18 video flips, "<<shown<<" matching ARGB bytes; max observed audio lead "<<max_late<<" samples\n";
        };
        verify(true,0); // preserve an independently generated, unmodified primary input
        auto file=readfile(argv[3]);
        check(file.size()>2048 && file[0x87]==2 && file[0x88]==0x1b && file[0xb8]==0x80,"unexpected source layout");
        std::swap_ranges(file.begin()+0x88,file.begin()+0xb8,file.begin()+0xb8);
        write(usr/"open.pam",file);verify(true,1); // directory order changed, video payload did not
        file[0x8d]=0x47; // selected LPCM substream does not exist in the generated PES
        write(usr/"open.pam",file);verify(false,1);
        file[0x8d]=0x40;
        file[0xbc]=0xe7; // selected AVC id now has no matching PES
        write(usr/"open.pam",file);verify(false,1);
        std::filesystem::copy_file(argv[3],usr/"open.pam",std::filesystem::copy_options::overwrite_existing);
        return 0;
    }
    check(argc>=4 && argc<=6,"expected codec, generated input, YUV, optional ARGB and ELF output");
    const bool show=argc>=5;
    bool avc=std::string_view(argv[1])=="avc";
    std::ifstream in(argv[2],std::ios::binary),ref(argv[3],std::ios::binary);
    check(in && ref,"cannot open generated codec input");
    auto read=[&](std::span<uint8_t> dst){in.read(reinterpret_cast<char*>(dst.data()),dst.size());return size_t(in.gcount());};
    std::vector<B> units;
    if(avc){AvcAnnexBUnits a(read);while(auto u=a.next())units.push_back(std::move(u->bytes));}
    else {MpegProgramStream ps(read);Mpeg2AccessUnits a(ps,0xe0);while(auto u=a.next())units.push_back(std::move(u->bytes));}
    check(units.size()==(avc?18:25),"unexpected encoded fixture length");
    const auto generated=make_elf(avc,units,show);HybridModuleManager mods;auto cpu=load_elf(generated,&mods);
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
    const auto rc=execute(cpu,4000000,&mods);
    if(rc!=42)std::cerr<<"guest rc="<<rc<<" aus="<<cpu.load(aus)<<" pics="<<cpu.load(pics)<<" end="<<cpu.load(seqdone)<<" error="<<cpu.load(error)<<"\n";
    check(rc==42 && cpu.load(worker_sp)!=cpu.load(main_sp),"guest decoder/callback did not complete");
    const size_t n=(avc?128*72:98*66)*3/2;
    if(!show)for(unsigned i=0;i<units.size();++i) {
        B want(n);ref.read(reinterpret_cast<char*>(want.data()),n);
        check(size_t(ref.gcount())==n && std::equal(want.begin(),want.end(),cpu.memory.begin()+outputs+i*stride),
              "guest callback GetPicture bytes mismatch");
    }
    if(show) {
        const auto& ctx=cpu.sysutil.gcm.context;
        check(ctx && !ctx->has_draw && !ctx->draw_since_flip && cpu.load(flips)==units.size() &&
              ctx->front==(units.size()-1)%2 && displayed==units.size() && argb.peek()==EOF,
              "guest flip advanced but movie did not reach presenter");
    } else check(ref.peek()==EOF,"extra YUV reference");
    check(!cpu.sysutil.video[avc],"guest module not unloaded");
    check(!resolve_hle("cellVdec",0xff6f6ebe),"unverified QueryAttr unexpectedly registered");
    std::cout<<(avc?"AVC":"MPEG2")<<": original PPU ELF, actual VDEC imports/callbacks, "
             <<units.size()<<" pictures and "<<(show?displayed*size_t(avc?128*72:98*66)*4:units.size()*n)
             <<(show?" exact presented ARGB bytes\n":" exact guest YUV bytes\n");
    if(argc==6) {
        std::ofstream elf(argv[5],std::ios::binary);elf.write(reinterpret_cast<const char*>(generated.data()),generated.size());
        check(bool(elf.flush()),"could not write original open movie ELF");
    }
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
