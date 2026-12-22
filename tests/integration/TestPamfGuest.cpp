#include "hle/HLEModule.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "loader/elf/ELFLoader.hpp"
#include "media/PamfProgram.hpp"
#include "../fixtures/SFO.hpp"
#include <array>
#include <fstream>
#include <iostream>
#include <span>
#include <string_view>

namespace {
constexpr uint32_t header_nid=0xca8181c1,extents_nid=0x44f5c9e3,header2_nid=0x90fc9a59,filter_nid=0x01067e22;
constexpr uint32_t init_nid=0xb8436ee5,count_nid=0x37f723f7,index_nid=0x041cc708,
    select_nid=0x461534b4,type_nid=0x9ab20793,info_nid=0x67fd273b,reader_filter_nid=0x71df326a;
constexpr unsigned video_filter=0x760,audio_filter=0x770;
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
    for(uint32_t type:{0u,1u,3u}) for(unsigned ch=0;ch<16;++ch) {
        check(!call(filter_nid,type,ch,video_filter,0) &&
            p.load(video_filter)==(type==3?0xbd:(0xe0|ch)) &&
            p.load(video_filter+4)==(type==3?(0x40|ch):0) &&
            p.load(video_filter+8)==(type==0) && !p.load(video_filter+12),"wrong PES filter bytes");
    }
    const auto prefilter=p.memory;
    auto filter_ticket=p.reservations.reserve(p.memory.size()-4,p.memory);
    for(auto [type,ch,out]:std::array<std::array<uint32_t,3>,4>{{{0,16,video_filter},{5,0,video_filter},
            {3,0,uint32_t(p.memory.size()-4)},{0,0,0}}})
        check(call(filter_nid,type,ch,out,0)==0x80610503 && p.memory==prefilter && filter_ticket->valid,
              "invalid filter partly wrote or destroyed a reservation");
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
    prefix(h,1,2);p.store(h+0x50,0x94);
    check(!call(header2_nid,h,6144,0,dst) && wide(dst)==2048 &&
          !call(header2_nid,h,6144,2,dst) && wide(dst)==0xe8,"wrong minimal prefix vs full header");
    check(!call(header2_nid,h,6144,3,0),"optional size output not honored");
    p.store(h+0x50,UINT32_MAX);
    const auto snapshot=p.memory;
    check(call(header2_nid,h,6144,2,dst)==0x80610502 && p.memory==snapshot &&
          call(header2_nid,h,6144,4,dst)==0x80610503 && p.memory==snapshot &&
          call(header2_nid,65536-16,0,2,dst)==0x80610503 && p.memory==snapshot,
          "malformed, unavailable or unsupported minimal-header query changed output");

}
void reader_checks() {
    constexpr unsigned h=0x400,reader=0x800,copy=0x900,type=0xa00,ch=0xa01;
    nova::Ppu p(8192);
    auto call=[&](uint32_t nid,uint64_t a,uint64_t b=0,uint64_t c=0,uint64_t d=0) {
        auto fn=nova::resolve_hle("cellPamf",nid);check(fn,"missing reader HLE");
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;fn(p);return p.gpr[3];
    };
    p.store(h,0x50414d46);p.store(h+4,0x30303431);p.store(h+8,1);p.store(h+12,2);
    p.store(h+0x50,0x94);p.store(h+0x70,0x74);p.store(h+0x82,0x62);p.store(h+0x6a,2);
    p.memory[h+0x6f]=p.memory[h+0x81]=1;p.memory[h+0x87]=2;
    // Deliberately audio first, different channels than the external AV fixture.
    p.memory[h+0x88]=0x80;p.memory[h+0x8c]=0xbd;p.memory[h+0x8d]=0x4a;
    p.memory[h+0x9a]=2;p.memory[h+0x9b]=1;p.memory[h+0x9c]=0x40;
    p.memory[h+0xb8]=2;p.memory[h+0xbc]=0xe7;
    std::fill_n(p.memory.begin()+reader,128,0xff);
    check(!call(init_nid,reader,h,0,2) && call(count_nid,reader)==2 && !call(index_nid,reader),
          "initial count or selection");
    check(!call(type_nid,reader,type,ch) && p.memory[type]==3 && p.memory[ch]==10,"wrong first LPCM track");
    std::copy_n(p.memory.begin()+reader,128,p.memory.begin()+copy);
    check(!call(select_nid,copy,1) && call(index_nid,copy)==1 && !call(index_nid,reader),
          "copied guest readers shared mutable state");
    check(!call(type_nid,copy,type,ch) && p.memory[type]==1 && p.memory[ch]==7,"wrong MPEG-2 selection");
    constexpr unsigned fmt=0xa20;
    std::fill_n(p.memory.begin()+fmt,40,0xa5);
    check(!call(info_nid,reader,fmt,40) && p.load(fmt)==1 && p.load(fmt+4)==0x02a50001 &&
          p.memory[fmt+8]==0xa5,"LPCM guest enums, ABI padding or output extent");
    check(!call(reader_filter_nid,reader,fmt) && p.load(fmt)==0xbd && p.load(fmt+4)==0x4a &&
          !p.load(fmt+8) && !p.load(fmt+12),"selected LPCM filter ID");
    const auto no_write=p.memory;
    check(call(info_nid,reader,fmt,7)==0x80610503 && p.memory==no_write &&
          call(info_nid,copy,p.memory.size()-7,24)==0x80610503 && p.memory==no_write,
          "undersized output wrote a partial record");
    // An independent feature-rich descriptor checks extended SAR, crop units,
    // color signaling, CABAC/deblocking fields and the rate enum as guest bytes.
    p.memory[h+0xb8]=0x1b;
    const std::array<uint8_t,26> header{100,40,0xc5,255,0,4,0,3,0,10,0,9,0,2,0,3,0,4,0,5,0xb0,1,13,1,0xd2,9};
    std::copy(header.begin(),header.end(),p.memory.begin()+h+0xc8);
    const std::array<uint8_t,32> avc_info{100,40,1,1,4,255,0,4,0,3,0,160,0,144,0,2,0,3,0,4,0,5,5,1,1,13,1,1,1,1,2,9};
    check(!call(info_nid,copy,fmt,32) && std::equal(avc_info.begin(),avc_info.end(),p.memory.begin()+fmt),
          "AVC ABI fields differ");
    p.memory[h+0xb8]=2;p.memory[h+0xc8]=0x48;
    std::fill_n(p.memory.begin()+fmt,40,0xa5);
    const std::array<uint8_t,24> m2v_info{1,1,1,5,255,0xa5,0,4,0,3,0,160,0,144,0,2,0,3,5,1,1,13,1,0xa5};
    check(!call(info_nid,copy,fmt,24) && std::equal(m2v_info.begin(),m2v_info.end(),p.memory.begin()+fmt) &&
          p.memory[fmt+24]==0xa5,"MPEG-2 ABI fields or padding differ");
    const auto before=p.memory;
    check(call(select_nid,copy,2)==0x80610503 && p.memory==before,"invalid selection changed reader");
    check(call(type_nid,reader,type,UINT32_MAX)==0x80610503 && p.memory==before,"wrong partial result");
    check(call(init_nid,reader,h,6144,1)==0x80610508 && p.memory==before,"pretended full verification");
    check(call(init_nid,reader,h,8192,0)==0x80610502 && p.memory==before,"accepted bad file size");
    check(call(init_nid,h,h,6144,0)==0x80610503 && p.memory==before,"overlapping header/reader");
    // A minimum header can end precisely at an unreadable next page.
    constexpr unsigned end_header=4096-0xe8;
    std::copy_n(p.memory.begin()+h,0xe8,p.memory.begin()+end_header);
    p.pages.protect(4096,4096,0);
    check(!call(init_nid,copy,end_header,6144,2) && call(count_nid,copy)==2,"read beyond the track table");
    const auto saved=p.memory;
    check(call(init_nid,4096-64,h,6144,0)==0x80610503 && p.memory==saved,"invalid reader wrote a prefix");
}
// Emit an original small PPU ELF. Its import table is consumed by the normal
// ELF loader. In mounted mode, the guest itself reads the header and first
// pack word, then closes its descriptor. The host does not fill those buffers.
void fixture(const char* filename,const char* own_pam,bool mounted=false,bool external=false) {
    constexpr unsigned entry=0x800,fail=0x1200,proc=0x400,imports=0x440,name=0x4a0,
        nids=0x180,stubs=0x1b0,code=0x1e0,prefix=0x1600,reader=0x1800,fmt=0x1900,direct_filter=0x1940,type=0x790,ch=0x791,out=0x580,sysmod=0x650,
        path=0x700,fd=0x740,count=0x748,word=0x750,disk_size=0x758;
    nova::Ppu image(0x1a00);
    image.store(0,0x7f454c46);image.store(4,0x02020100);image.store(16,0x00020015);
    image.store(20,1);image.store(28,entry);image.store(36,64);image.store(52,0x00400038);
    image.store(56,0x00020000);image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,image.memory.size());
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);image.store(proc+24,imports);image.store(proc+28,imports+88);
    image.store(imports,0x2c000001);image.store(imports+4,11);image.store(imports+16,name);
    image.store(imports+20,nids);image.store(imports+24,stubs);
    std::memcpy(image.memory.data()+name,"cellPamf",9);
    constexpr std::array<uint32_t,11> ids{header_nid,extents_nid,header2_nid,filter_nid,
        init_nid,count_nid,index_nid,select_nid,type_nid,info_nid,reader_filter_nid};
    for(unsigned i=0;i<ids.size();++i) {
        image.store(nids+4*i,ids[i]);image.store(stubs+4*i,code+4*i);image.store(code+4*i,0x4e800020);
    }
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
        input_size=uint32_t(len);in.seekg(0);
        if(!mounted) in.read(reinterpret_cast<char*>(image.memory.data()+prefix),0xe8);
        check(bool(in),"could not read generated prefix");
    } else {
        image.store(prefix,0x50414d46);image.store(prefix+4,0x30303431);
        image.store(prefix+8,1);image.store(prefix+12,2);image.store(prefix+0x50,0x64);
        image.store(prefix+0x70,0x44);image.store(prefix+0x82,0x32);image.store(prefix+0x6a,1);
        image.memory[prefix+0x6f]=image.memory[prefix+0x81]=image.memory[prefix+0x87]=1;
        image.memory[prefix+0x88]=2;image.memory[prefix+0x8c]=0xe0;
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
    auto syscall=[&](unsigned id){imm(11,id);emit(0x44000002);check_r3(0);};
    auto load_fd=[&](){emit(0x80600000|fd);}; // lwz r3,fd(0)
    if(mounted) {
        constexpr char file[]="/dev_bdvd/PS3_GAME/USRDIR/open.pam";
        std::memcpy(image.memory.data()+path,file,sizeof(file));
        imm(3,path);imm(4,0);imm(5,fd);imm(6,0);syscall(801);
        load_fd();imm(4,0);imm(5,2);imm(6,disk_size);syscall(818);
        check_word(disk_size,0);check_word(disk_size+4,input_size);
        load_fd();imm(4,0);imm(5,0);imm(6,count);syscall(818);
        load_fd();imm(4,prefix);imm(5,0x54);imm(6,count);syscall(802);check_word(count+4,0x54);
        args(input_size);imm(5,2);imm(6,out);bl(code+8);check_r3(0);
        load_fd();imm(4,0);imm(5,0);imm(6,count);syscall(818);
        load_fd();imm(4,prefix);emit(0x80a00000|(out+4));imm(6,count);syscall(802);
        check_word(count+4,0xe8);
    }
    args(input_size);if(mounted) emit(0xe8800000|disk_size); // ld r4,file length reported by LV2
    bl(code+4);check_r3(0);
    check_word(out,0);check_word(out+4,2048);check_word(out+8,0);check_word(out+12,input_size-2048);
    if(mounted) {
        load_fd();emit(0xe8800000|out);imm(5,0);imm(6,count);syscall(818); // guest seeks its returned offset
        check_word(count+4,2048);
        load_fd();imm(4,word);imm(5,4);imm(6,count);syscall(802);
        check_word(count+4,4);check_word(word,0x000001ba);
        load_fd();syscall(804);
    }
    args(input_size);imm(5,2);imm(6,out);bl(code+8);check_r3(0);check_word(out+4,own_pam?0xe8:0xb8);
    args(input_size+1);bl(code+4);check_r3(0x80610502);check_word(out+12,input_size-2048);
    args(0);imm(5,out+8);bl(code);check_r3(0);check_word(out+12,2048);
    imm(3,reader);imm(4,prefix);imm(5,input_size);imm(6,2);bl(code+16);check_r3(0);
    imm(3,reader);bl(code+20);check_r3(own_pam?2:1);
    imm(3,reader);bl(code+24);check_r3(0);
    auto filter_selected=[&](unsigned buffer) {
        imm(3,reader);imm(4,type);imm(5,ch);bl(code+32);check_r3(0);
        emit(0x88600000|type);emit(0x88800000|ch); // lbz from returned guest type and channel
        imm(5,buffer);bl(code+12);check_r3(0);
    };
    filter_selected(video_filter);
    check_word(video_filter,0xe0);check_word(video_filter+8,own_pam?1:0);
    imm(3,reader);imm(4,fmt);imm(5,32);bl(code+36);check_r3(0);
    imm(3,reader);imm(4,direct_filter);bl(code+40);check_r3(0);check_word(direct_filter,0xe0);
    if(external) {
        check_word(fmt,0x4d1e0100);check_word(fmt+8,128); // Main@3.0, 128 coded samples wide
        check_word(fmt+12,80u<<16);check_word(fmt+20,4u<<16); // 80 - 2*4 = 72 displayed rows
    }
    if(own_pam) {
        imm(3,reader);imm(4,1);bl(code+28);check_r3(0);
        imm(3,reader);bl(code+24);check_r3(1);
        filter_selected(audio_filter);
        check_word(audio_filter,0xbd);check_word(audio_filter+4,0x40);
        imm(3,reader);imm(4,fmt);imm(5,8);bl(code+36);check_r3(0);
        check_word(fmt,1);emit(0x88600000|(fmt+4));check_r3(2);
        emit(0xa0600000|(fmt+6));check_r3(1); // lhz bit-depth enum = 16-bit
        imm(3,reader);imm(4,direct_filter);bl(code+40);check_r3(0);
        check_word(direct_filter,0xbd);check_word(direct_filter+4,0x40);
    }
    module(2,0);module(0,0x80012003);
    auto quit=[&](uint32_t result){imm(3,result);imm(11,3);emit(0x44000002);};
    quit(42);check(pc<fail,"test ELF exceeds code budget");pc=fail;quit(9);
    std::ofstream f(filename,std::ios::binary);
    f.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());check(bool(f),"ELF write failed");
}
void stream_from_disc(const char* own_clip,const std::filesystem::path& root,bool packets=false) {
    // No EBOOT or disc boot path is used. Load only the original generated ELF.
    const auto game=root/"PS3_GAME";std::filesystem::create_directories(game/"USRDIR");
    std::filesystem::copy_file(own_clip,game/"USRDIR"/"open.pam",std::filesystem::copy_options::overwrite_existing);
    const auto info=sample_sfo();
    {std::ofstream out(game/"PARAM.SFO",std::ios::binary);
     out.write(reinterpret_cast<const char*>(info.data()),info.size());check(bool(out),"cannot write test SFO");}
    const auto elf=root/"open.elf";const auto file=elf.string();
    fixture(file.c_str(),own_clip,true,packets);
    std::ifstream in(elf,std::ios::binary);std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in),{}};
    check(!bytes.empty(),"missing generated ELF");
    nova::HybridModuleManager modules;auto cpu=nova::load_elf(bytes,&modules);
    cpu.sysutil.disc=std::make_shared<nova::Bdvd>(root);
    check(nova::execute(cpu,1000000,&modules)==42,"PPU could not read, size, seek and identify a real pack");
    if(packets) {
        // The native harness, not a guest demux API, checks the guest-written
        // filters against actual packets from the independent external mux.
        auto parse=[&](bool audio) {
            std::ifstream test(own_clip,std::ios::ate|std::ios::binary);
            const auto size=test.tellg();check(size>0,"missing reference input");test.seekg(0);
            nova::media::PamfProgram clip([&](std::span<uint8_t> dst){
                test.read(reinterpret_cast<char*>(dst.data()),dst.size());return size_t(test.gcount());
            },uint64_t(size));
            nova::media::MpegProgramStream ps([&](auto dst){return clip.read(dst);});
            const unsigned base=audio?audio_filter:video_filter;
            const uint32_t major=cpu.load(base),minor=cpu.load(base+4);
            size_t count=0,bytes=0;
            while(auto packet=audio?ps.next_private1():ps.next_video()) {
                if(packet->stream_id!=major || (audio && (packet->bytes.empty() || packet->bytes[0]!=minor))) continue;
                if(audio) check(packet->bytes.size()>=4,"short LPCM private subheader");
                ++count;bytes+=packet->bytes.size()-(audio?4:0);
            }
            check(count && bytes,"guest filter did not select actual PES payload");
            if(audio) check(bytes==34560*4,"guest filter lost or included incorrect stereo PCM payload");
            return count;
        };
        const auto v=parse(false),a=parse(true);
        std::cout<<"Guest-produced AVC/LPCM filters matched "<<v<<" video PES and "<<a<<" audio PES"<<'\n';
    }
    std::cout<<"PPU exit: 42; guest filesystem read header and first program-stream pack"<<'\n';
}

// A complete ordinary, generated 0041 envelope with a one-sector program
// stream made of a pack, one padding packet and an end code. No codec data.
void minimal_disc() {
    const std::filesystem::path root="pamf-open-mini-fixture";
    std::filesystem::create_directories(root);
    const auto input=(root/"source.pam").string();
    nova::Ppu file(4096);
    file.store(0,0x50414d46);file.store(4,0x30303431);file.store(8,1);file.store(12,1);
    file.store(0x50,0x94);file.store(0x70,0x74);file.store(0x82,0x62);file.store(0x6a,2);
    file.memory[0x6f]=file.memory[0x81]=1;file.memory[0x87]=2;
    file.memory[0x88]=0x1b;file.memory[0x8c]=0xe0;
    file.memory[0xb8]=0x80;file.memory[0xbc]=0xbd;file.memory[0xbd]=0x40;
    file.memory[0xca]=2;file.memory[0xcb]=1;file.memory[0xcc]=0x40;
    const std::array<uint8_t,20> pack{0,0,1,0xba,0x44,0,4,0,4,1,0,0,3,0xf8,0,0,1,0xbe,7,0xe8};
    std::copy(pack.begin(),pack.end(),file.memory.begin()+2048);
    std::fill(file.memory.begin()+2048+pack.size(),file.memory.end()-4,0xff);file.store(4092,0x000001b9);
    {std::ofstream out(input,std::ios::binary);
     out.write(reinterpret_cast<const char*>(file.memory.data()),file.memory.size());check(bool(out),"cannot write test pack");}
    stream_from_disc(input.c_str(),root/"mounted");
}

void formats(const char* path,const char* oracle,bool avc) {
    std::ifstream in(path,std::ios::binary|std::ios::ate),ref(oracle);
    const auto size=in.tellg();check(size>2048 && ref,"missing format oracle");in.seekg(0);
    nova::Ppu p(65536);constexpr unsigned h=1024,reader=4096,out=8192;
    in.read(reinterpret_cast<char*>(p.memory.data()+h),2048);check(bool(in),"short format header");
    auto call=[&](unsigned nid,uint64_t a,uint64_t b,uint64_t c,uint64_t d=0){
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;nova::resolve_hle("cellPamf",nid)(p);return p.gpr[3];};
    check(!call(init_nid,reader,h,uint64_t(size),2) && !call(info_nid,reader,out,32),"guest format query failed");
    auto u16=[&](unsigned i){return (unsigned(p.memory[out+i])<<8)|p.memory[out+i+1];};
    unsigned w=0,ht=0,level=0;bool main=false;
    for(std::string line;std::getline(ref,line);) {
        if(line.starts_with("width="))w=std::stoul(line.substr(6));
        else if(line.starts_with("height="))ht=std::stoul(line.substr(7));
        else if(line.starts_with("level="))level=std::stoul(line.substr(6));
        else if(line=="profile=Main")main=true;
    }
    check(w && ht && main,"missing independent profile or dimensions");
    if(avc) {
        check(p.memory[out]==77 && p.memory[out+1]==level && p.memory[out+2]==1 &&
              u16(10)-2*(u16(14)+u16(16))==w && u16(12)-2*(u16(18)+u16(20))==ht,
              "guest AVC profile/level/cropped sample dimensions disagree with original ES");
    } else {
        check(p.memory[out]==1 && level==8 && u16(14)==w && u16(16)==ht &&
              u16(10)==((w+15)/16)*16 && u16(12)==((ht+15)/16)*16,
              "guest MPEG-2 profile/level/sample dimensions disagree with original ES");
    }
    std::cout<<"Guest format: "<<w<<"x"<<ht<<" Main, coded "<<u16(10)<<"x"<<u16(12)<<"\n";
}

}
int main(int argc,char** argv) try {
    if(argc==1) {direct();reader_checks();}
    else if((argc==3 || argc==4) && std::string_view(argv[1])=="--fixture")
        fixture(argv[2],argc==4?argv[3]:nullptr,false,argc==4);
    else if(argc==3 && std::string_view(argv[1])=="--mounted") stream_from_disc(argv[2],"pamf-open-external-disc",true);
    else if(argc==2 && std::string_view(argv[1])=="--mini") minimal_disc();
    else if(argc==5 && std::string_view(argv[1])=="--format") formats(argv[2],argv[3],std::string_view(argv[4])=="avc");
    else return 2;
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
