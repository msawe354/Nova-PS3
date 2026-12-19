#include "loader/GameLoader.hpp"
#include "kernel/LV2Kernel.hpp"
#include "hle/HLEModule.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "../fixtures/SFO.hpp"
#include <fstream>
#include <sstream>
int main() {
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
    if(nova::boot(root,true,false,out) || !out.str().contains("TEST00001") ||
       !out.str().contains("PPU exit: 42")) return 1;
    std::fstream(bin,std::ios::binary|std::ios::in|std::ios::out).seekp(263).put(1);
    out.str("");
    if(nova::boot(game,true,false,out)!=4 || out.str().contains("PPU exit")) return 2;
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
    r[3]=64; r[4]=0; r[5]=128;
    nova::resolve_hle("cellFs",0x718bf5f8)(cpu);
    if(r[3]) return 3;
    nova::Lv2 kernel;
    auto call=[&](unsigned nr,uint64_t b,unsigned c) {
        r[11]=nr; r[3]=cpu.load(128); r[4]=b; r[5]=c; r[6]=144;
        kernel.dispatch(cpu);
        return r[3];
    };
    if(call(818,-4,2) || cpu.load(148)!=data.size()-4) return 4;
    if(!call(802,4095,8) || call(802,256,8) || cpu.load(148)!=4) return 5;
    if(std::memcmp(cpu.memory.data()+256,data.data()+data.size()-4,4)) return 6;
    if(call(802,256,8) || cpu.load(148) || call(804,0,0) || !call(802,256,8)) return 7;
    auto mount=nova::resolve_hle("cellSysutil",0x1e7bff94);
    cpu.store(1024,0x41424300);
    r[3]=1024;mount(cpu);
    if(r[3] || std::strcmp(reinterpret_cast<char*>(cpu.memory.data()+1056),"/dev_hdd1/cache")) return 11;
    std::strcpy(reinterpret_cast<char*>(cpu.memory.data()+64),"/dev_hdd1/cache/data.bin");
    r[3]=64;r[4]=0x202;r[5]=128;
    nova::resolve_hle("cellFs",0x718bf5f8)(cpu);
    if(r[3] || call(803,1024,4) || cpu.load(148)!=4) return 12;
    r[3]=1024;mount(cpu);
    if(r[3]!=1 || call(818,0,0) || call(802,256,8) || cpu.load(256)!=0x41424300) return 13;
    nova::resolve_hle("cellSysutil",0x744c1544)(cpu);
    if(r[3] || !call(802,256,8)) return 14;
}
