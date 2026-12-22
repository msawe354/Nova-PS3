#include "hle/HLEModule.hpp"
#include "core/Emulator.hpp"
#include "loader/elf/ELFLoader.hpp"
#include <fstream>
#include <iostream>
namespace {
void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
}
// Original ELF. The same bytes must report no devices when launched directly
// and report the test source only if the harness actually attaches it.
static std::vector<uint8_t> guest() {
    using namespace nova;Ppu p(0x1600);
    p.store(0,0x7f454c46);p.store(4,0x02020100);p.store(16,0x00020015);p.store(20,1);p.store(28,0x800);
    p.store(36,64);p.store(52,0x00400038);p.store(56,0x00020000);p.store(64,1);p.store(68,7);
    p.store(100,p.memory.size());p.store(108,p.memory.size());p.store(120,0x60000002);p.store(140,0x400);p.store(164,32);
    p.store(0x400,32);p.store(0x404,0x1b434cec);p.store(0x418,0x440);p.store(0x41c,0x46c);
    constexpr unsigned nids[]{0x433f6ec0,0xa5f85e4d,0x1f71ecbe,0x2f1774d5,0xff0a21b7,0x4ab1fa77,0xbfce3285};
    p.store(0x440,0x2c000001);p.store(0x444,7);p.store(0x450,0x500);p.store(0x454,0x520);p.store(0x458,0x540);
    std::memcpy(p.memory.data()+0x500,"sys_io",7);
    for(unsigned i=0;i<7;++i){p.store(0x520+i*4,nids[i]);p.store(0x540+i*4,0x560+i*4);p.store(0x560+i*4,0x4e800020);}
    unsigned pc=0x800;
    auto emit=[&](unsigned w){p.store(pc,w);pc+=4;};
    auto li=[&](unsigned reg,unsigned v){emit(0x38000000|(reg<<21)|(v&65535));};
    auto bl=[&](unsigned i){emit(0x48000001|((0x560+i*4-pc)&0x03fffffc));};
    auto eq=[&](unsigned r,unsigned v){emit(0x2c000000|(r<<16)|(v&65535));emit(0x40820000|((0xe00-pc)&0xfffc));};
    auto quit=[&](unsigned code){li(3,code);li(11,3);emit(0x44000002);};
    li(3,7);bl(0);eq(3,0);li(3,0);li(4,0);bl(1);eq(3,0);
    li(3,0);li(4,0x1000);bl(2);emit(0x7c7d1b78); // save GetConfiguration status in r29
    li(3,0x1200);bl(3);eq(3,0);
    emit(0x8860120c);emit(0x2c030000);const auto absent=pc;emit(0x41820000);
    eq(3,1);eq(29,0);emit(0x80601008);eq(3,0);
    li(3,0);li(4,0x1100);bl(4);eq(3,0);
    emit(0x80601108);emit(0x2c030000);const auto neutral=pc;emit(0x41820000);
    eq(3,1);emit(0xa0c0110c);eq(6,4); // one raw HID A
    emit(0x80601000);emit(0x80801104);emit(0x80a01100);bl(5);eq(3,97);
    li(3,0);li(4,0x1100);bl(4);eq(3,0);emit(0x80601108);eq(3,0);bl(6);eq(3,0);quit(43);
    // Attached does not mean focused. A headless Win32 CLI must expose an
    // opted-in port but never another application's keys, modifiers or LEDs.
    p.store(neutral,0x41820000|((pc-neutral)&0xfffc));
    emit(0x80601100);eq(3,0);emit(0x80601104);eq(3,0);emit(0x8060110c);eq(3,0);
    li(3,0);li(4,0x1100);bl(4);eq(3,0);emit(0x80601108);eq(3,0);bl(6);eq(3,0);quit(44);
    p.store(absent,0x41820000|((pc-absent)&0xfffc));emit(0x6fbd8012);eq(29,0x1007);
    emit(0x80601204);eq(3,0);bl(6);eq(3,0);quit(42);
    check(pc<0xe00,"guest program overlap");pc=0xe00;quit(9);
    std::fill_n(p.memory.data()+0x1100,136,0xcc); // successful reads must populate the output
    return p.memory;
}
int main(int argc,char** argv) try {
    if(argc==3 && std::string_view(argv[1])=="--fixture"){
        auto image=guest();std::ofstream f(argv[2],std::ios::binary);
        f.write(reinterpret_cast<const char*>(image.data()),image.size());check(bool(f.flush()),"ELF write");return 0;
    }
    using namespace nova;
    Ppu p(2*65536);
    constexpr unsigned init=0x433f6ec0,end=0xbfce3285,info=0x2f1774d5,
        config=0x1f71ecbe,set=0xa5f85e4d,read=0xff0a21b7,convert=0x4ab1fa77,out=0x1200;
    auto call=[&](unsigned nid,uint64_t a=0,uint64_t b=0,uint64_t c=0,uint64_t d=0) {
        auto fn=resolve_hle("sys_io",nid);check(fn,"missing ClassiCube keyboard import");
        p.gpr[3]=a;p.gpr[4]=b;p.gpr[5]=c;p.gpr[6]=d;fn(p);return p.gpr[3];
    };
    p.sysutil.keyboard_sampler=[](unsigned,KeyboardSample&){return false;};
    check(call(info,out)==0x80121004 && call(init,0)==0x80121002 && !call(init,7) &&
          call(init,7)==0x80121003,"initialization lifecycle");
    check(!call(set,0,0) && !call(info,out) && p.load(out)==7 && !p.load(out+4) &&
          !p.memory[out+12] && call(config,0,out)==0x80121007,"headless keyboard falsely connected");
    bool connected=true;unsigned polls=0;KeyboardSample input{};
    p.sysutil.keyboard_sampler=[&](unsigned port,KeyboardSample& v){++polls;v=input;return port==0 && connected;};
    check(!call(config,0,out) && p.load(out)==0 && p.load(out+4)==0 && !p.load(out+8),"wrong advertised format");
    input.down.set(4);input.modifiers=2;
    auto before=p.memory;auto old=polls;
    check(call(read,0,p.memory.size()-4)==0x80121002 && p.memory==before && polls==old,"short buffer ate pending key");
    check(!call(read,0,out) && p.load(out+4)==2 && p.load(out+8)==2 && p.load(out+12)==4,"raw modifier/press");
    check(!call(read,0,out) && !p.load(out+8),"held key repeated without event");
    input.down.reset(4);check(!call(read,0,out) && p.load(out+8)==1 && !p.load(out+12),"missing release event");
    check(call(convert,0,2,0,4)=='A' && call(convert,0,0,0,4)=='a' && call(convert,0,0,2,4)=='A' && call(convert,0,2,2,4)=='a' &&
          call(convert,0,0x20,0,30)=='!' && call(convert,0,0,0,82)==0x8052,"US text or raw navigation conversion");
    connected=false;check(!call(info,out) && !p.load(out+4) && call(read,0,out)==0x80121007,"disconnect not seen");
    connected=true;input.down.set(7);input.modifiers=0;check(!call(set,0,1) && !call(config,0,out) && p.load(out+8)==1 &&
          !call(read,0,out) && p.load(out+8)==1 && (p.load(out+12)>>16)=='d',"ASCII reconnect lost a real key");
    p.sysutil.keyboard_sampler=[&](unsigned port,KeyboardSample& v){v=input;return port==0 || port==2;};
    check(!call(set,2,0) && !call(info,out) && p.load(out+4)==2 && p.memory[out+12] && p.memory[out+14] &&
          !p.memory[out+13],"device topology is not per port");
    check(!call(read,2,out) && p.load(out+8)==1 && (p.load(out+12)>>16)==7 &&
          !call(read,0,out) && !p.load(out+8),"sharing one physical snapshot leaked between ports");
    check(!call(end) && call(read,0,out)==0x80121004,"end did not clear state");
    p.gpr[3]=0x17;resolve_hle("cellSysmodule",0x32267a31)(p);
    check(!p.gpr[3] && !call(init,1),"explicit sys_io load");
    p.gpr[3]=0x17;resolve_hle("cellSysmodule",0x112a5ee9)(p);
    check(!p.gpr[3] && call(info,out)==0x80121004,"unload left the keyboard manager alive");
    auto image=guest();HybridModuleManager mods;auto cpu=load_elf(image,&mods);
    cpu.sysutil.keyboard_sampler=[](unsigned port,KeyboardSample& v){v.down.set(4);return port==0;};
    check(execute(cpu,2000,&mods)==43,"guest failed to query, read and convert its attached keyboard");
    HybridModuleManager neutral_mods;auto neutral=load_elf(image,&neutral_mods);
    neutral.sysutil.keyboard_sampler=[](unsigned port,KeyboardSample&){return port==0;};
    check(execute(neutral,2000,&neutral_mods)==44,"attached unfocused keyboard not handled separately from missing or pressed");
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
