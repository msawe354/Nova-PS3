#include "loader/GameLoader.hpp"
#include "core/runtime/RuntimeBudget.hpp"
#include "kernel/LV2Kernel.hpp"
#include "hle/HLEModule.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "../fixtures/SFO.hpp"
#include <fstream>
#include <sstream>
int main() {
    if(nova::disc_budget(nullptr)!=100000000 || nova::disc_budget("1")!=1 ||
       nova::disc_budget("1000000000")!=1000000000) return 60;
    for(auto value:{"","0","1e6","-1"," 2","2 ","1000000001","4294967296"}) {
        try { nova::disc_budget(value); return 61; }
        catch(const std::invalid_argument&) {}
    }
    namespace fs=std::filesystem;
    fs::path root="test-disc";
    auto game=root/"PS3_GAME";
    fs::create_directories(game/"USRDIR");
    auto data=sample_sfo();
    std::ofstream(game/"PARAM.SFO",std::ios::binary).write(
        reinterpret_cast<const char*>(data.data()),data.size());
    auto bin=game/"USRDIR"/"EBOOT.BIN";
    fs::copy_file("nova-demo.self",bin,fs::copy_options::overwrite_existing);
    std::ostringstream out;
    if(nova::boot(root,true,nova::BootAction::CheckImports,out) ||
       !out.str().contains("TEST00001") || !out.str().contains("Static check") ||
       out.str().contains("PPU entry") || out.str().contains("PPU exit")) return 28;
    out.str("");
    if(nova::boot(root,true,nova::BootAction::Execute,out) || !out.str().contains("TEST00001") ||
       !out.str().contains("PPU exit: 42")) return 1;
    std::fstream(bin,std::ios::binary|std::ios::in|std::ios::out).seekp(263).put(1);
    out.str("");
    if(nova::boot(game,true,nova::BootAction::Execute,out)!=4 || out.str().contains("PPU exit")) return 2;
    // An external ELF must run independently of the unusable on-disc executable.
    out.str("");
    if(nova::boot("nova-demo.elf",false,nova::BootAction::Execute,out,{},{},game) ||
       !out.str().contains("TEST00001") || !out.str().contains("PPU exit: 42")) return 64;
    nova::Ppu cpu(4096);
    cpu.sysutil.disc=std::make_shared<nova::Bdvd>(root);
    cpu.sysutil.metadata=nova::parse_sfo(data);
    cpu.gpr[3]=0x3e;
    nova::resolve_hle("cellSysmodule",0x32267a31)(cpu);
    auto gamecall=[&](unsigned id,unsigned a,unsigned b,unsigned c=0) {
        cpu.gpr[3]=a; cpu.gpr[4]=b; cpu.gpr[5]=c; cpu.gpr[6]=0;
        nova::resolve_hle("cellGame",id)(cpu);
        return cpu.gpr[3];
    };
    if(gamecall(0xf52639ea,512,516,520) || cpu.load(512)!=1 ||
       gamecall(0x70acec67,600,700) || !gamecall(0x70acec67,600,700)) return 8;
    if(std::strcmp(reinterpret_cast<char*>(cpu.memory.data()+700),"/dev_bdvd/PS3_GAME/USRDIR")) return 9;
    if(gamecall(0x3a5d726a,100,800,10) ||
       std::strcmp(reinterpret_cast<char*>(cpu.memory.data()+800),"TEST00001")) return 10;
    std::strcpy(reinterpret_cast<char*>(cpu.memory.data()+64),"/dev_bdvd/PS3_GAME/PARAM.SFO");
    auto& r=cpu.gpr;
    auto stat=[&](const char* path,unsigned out=1536) {
        std::strcpy(reinterpret_cast<char*>(cpu.memory.data()+64),path);
        r[3]=64; r[4]=out;
        nova::resolve_hle("sys_fs",0x7de6dced)(cpu);
        return r[3];
    };
    cpu.store(1588,0xfeedface);
    if(stat("/dev_bdvd/PS3_GAME/") || cpu.load(1536)!=0040555) return 15;
    if(stat("/dev_bdvd/../PARAM.SFO")!=0x80010006 || stat("/dev_bdvd/absent")!=0x80010006) return 16;
    if(stat("/dev_bdvd/PS3_GAME/PARAM.SFO",4045)!=0x8001000d) return 17;
    if(stat("/dev_bdvd/PS3_GAME/PARAM.SFO") || cpu.load(1536)!=0100444 ||
       cpu.load(1576)!=data.size() || cpu.load(1584)!=2048 || cpu.load(1588)!=0xfeedface) return 18;
    r[3]=64; r[4]=0; r[5]=128;
    nova::resolve_hle("cellFs",0x718bf5f8)(cpu);
    if(r[3]) return 3;
    nova::Lv2 kernel;
    auto call=[&](unsigned nr,uint64_t b,unsigned c) {
        r[11]=nr; r[3]=cpu.load(128); r[4]=b; r[5]=c; r[6]=144;
        kernel.dispatch(cpu);
        return r[3];
    };
    if(call(809,1664,0) || std::memcmp(cpu.memory.data()+1536,cpu.memory.data()+1664,52)) return 19;
    if(call(818,-4,2) || cpu.load(148)!=data.size()-4) return 4;
    if(!call(802,4095,8) || call(802,256,8) || cpu.load(148)!=4) return 5;
    if(std::memcmp(cpu.memory.data()+256,data.data()+data.size()-4,4)) return 6;
    if(call(802,256,8) || cpu.load(148) || call(804,0,0) || !call(802,256,8)) return 7;
    auto mount=nova::resolve_hle("cellSysutil",0x1e7bff94);
    cpu.store(1024,0x41424300);
    r[3]=1024;mount(cpu);
    if(r[3] || std::strcmp(reinterpret_cast<char*>(cpu.memory.data()+1056),"/dev_hdd1/cache")) return 11;
    auto mkdir=[&](const char* path) {
        std::strcpy(reinterpret_cast<char*>(cpu.memory.data()+64),path);
        r[3]=64; r[4]=0700;
        nova::resolve_hle("sys_fs",0xba901fe6)(cpu);
        return r[3];
    };
    if(mkdir("/dev_hdd1/cache/dir/child")!=0x80010006 || mkdir("/dev_hdd1/cache/dir") ||
       mkdir("/dev_hdd1/cache/dir")!=0x80010014 || !mkdir("/dev_hdd1/cache/..") ||
       stat("/dev_hdd1/cache/dir") || cpu.load(1536)!=0040700) return 22;
    std::strcpy(reinterpret_cast<char*>(cpu.memory.data()+64),"/dev_hdd1/cache/dir/data.bin");
    r[3]=64;r[4]=0x202;r[5]=128;
    nova::resolve_hle("cellFs",0x718bf5f8)(cpu);
    if(r[3] || call(803,1024,4) || cpu.load(148)!=4) return 12;
    if(stat("/dev_hdd1/cache/dir/data.bin") || cpu.load(1576)!=4 || cpu.load(1584)!=4096 ||
       call(809,1664,0) || std::memcmp(cpu.memory.data()+1536,cpu.memory.data()+1664,52)) return 20;
    r[3]=1024;mount(cpu);
    if(r[3]!=1 || call(818,0,0) || call(802,256,8) || cpu.load(256)!=0x41424300) return 13;
    r[3]=0xe;nova::resolve_hle("cellSysmodule",0x32267a31)(cpu);
    if(r[3]) return 62;
    r[3]=0xe;nova::resolve_hle("cellSysmodule",0x112a5ee9)(cpu);
    if(r[3] || call(802,256,8)!=0x8001002a || stat("/dev_hdd1/cache/dir/data.bin")) return 63;
    nova::resolve_hle("cellSysutil",0x744c1544)(cpu);
    if(r[3] || !call(802,256,8)) return 14;
    if(!call(809,1664,0) || stat("/dev_hdd1/cache/dir/data.bin")!=0x80010006 ||
       stat("/dev_hdd1/cache/dir")!=0x80010006) return 21;
    const auto text=[&](unsigned offset){return reinterpret_cast<char*>(cpu.memory.data()+offset);};
    std::strcpy(text(1800),"../escape");
    if(gamecall(0xdb9819f3,3,1800,1900)!=0x8002cb07) return 23;
    std::strcpy(text(1800),"TEST00001");
    if(gamecall(0xdb9819f3,3,1800,1900)!=2 || cpu.load(1900)!=65536 ||
       cpu.load(1904)!=0 || gamecall(0x70acec67,600,700) || *text(600) || *text(700)) return 24;
    std::strcpy(text(2048),"Test game");
    std::strcpy(text(2176),"TEST00001");
    std::strcpy(text(2188),"01.00");
    if(gamecall(0xdb9819f3,3,1800,1900)!=2 || !gamecall(0x42a2e133,2048,600,4094) ||
       gamecall(0x42a2e133,2048,600,700) || gamecall(0x70acec67,600,700) ||
       std::strcmp(text(700),"/dev_hdd0/game/TEST00001/USRDIR")) return 25;
    std::strcpy(text(64),"/dev_hdd0/game/TEST00001/USRDIR/settings");
    r[3]=64; r[4]=0x202; r[5]=128;
    nova::resolve_hle("sys_fs",0x718bf5f8)(cpu);
    if(r[3] || call(803,2048,10)) return 26;
    nova::resolve_hle("cellSysutil",0x744c1544)(cpu);
    if(r[3] || call(818,0,0) || call(802,256,10) || std::strcmp(text(256),"Test game") ||
       call(804,0,0) || gamecall(0xdb9819f3,3,1800,1900) || cpu.load(1904)!=1 ||
       gamecall(0x70acec67,600,700) || std::strcmp(text(600),"/dev_hdd0/game/TEST00001")) return 27;
    auto fs_call=[&](unsigned id,unsigned a,unsigned b=0,unsigned c=0) {
        r[3]=a;r[4]=b;r[5]=c;
        nova::resolve_hle("sys_fs",id)(cpu);
        return r[3];
    };
    constexpr unsigned open_dir=0x3f61245c,read_dir=0x5c74903d,close_dir=0xff42dcc3;
    std::strcpy(text(64),"/dev_hdd0/game/TEST00001/USRDIR");
    if(fs_call(open_dir,64,128) || !fs_call(0x2796fdf3,64)) return 29;
    auto dirfd=cpu.load(128);
    if(!fs_call(read_dir,dirfd,4000,188)) return 30;
    for(auto expected:{".","..","settings"})
        if(fs_call(read_dir,dirfd,1024,188) || cpu.load(192)!=258 ||
           std::strcmp(text(1026),expected)) return 31;
    if(fs_call(read_dir,dirfd,1024,188) || cpu.load(192) || fs_call(close_dir,dirfd) ||
       !fs_call(close_dir,dirfd)) return 32;
    std::strcpy(text(64),"/dev_hdd0/game/TEST00001/USRDIR/settings");
    if(fs_call(0xaa3b4bcd,64,152,160) || cpu.load(152)!=4096 || cpu.load(164)!=16383 ||
       fs_call(0x7f4677a8,64) || !fs_call(0x7f4677a8,64)) return 33;
    std::strcpy(text(64),"/dev_hdd0/game/TEST00001/USRDIR");
    if(fs_call(0x2796fdf3,64)) return 34;
    std::strcpy(text(64),"/dev_bdvd/PS3_GAME");
    if(fs_call(open_dir,64,128) || fs_call(close_dir,cpu.load(128)) || !fs_call(0x2796fdf3,64)) return 35;
}
