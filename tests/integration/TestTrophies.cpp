#include "hle/HLEModule.hpp"
#include "storage/trophies/TrophyDatabase.hpp"
#include <cstring>
#include <fstream>
#include <string>
using namespace nova;
int main(int argc,char** argv) {
    if(argc==2) {
        std::ifstream file(argv[1],std::ios::binary|std::ios::ate);
        if(!file || file.tellg()<=0 || file.tellg()>64*1024*1024) return 40;
        std::vector<uint8_t> bytes(file.tellg());
        if(!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()),bytes.size())) return 41;
        return TrophyDatabase::parse(bytes).count?0:42;
    }
    const std::string xml=R"(<trophyconf><trophy id="000" ttype="P" pid="-1"/>
        <trophy id="001" ttype="B" pid="0"/><trophy id="002" ttype="S" pid="0"/></trophyconf>)";
    std::vector<uint8_t> bytes(128+xml.size());
    auto set=[&](unsigned at,unsigned value) {
        for(int i=0;i<4;i++) bytes[at+i]=value>>(24-8*i);
    };
    set(0,0xdca24d00);set(4,1);set(12,bytes.size());set(16,1);set(20,64);
    std::memcpy(bytes.data()+64,"TROPCONF.SFM",12);
    set(100,128);set(108,xml.size());std::memcpy(bytes.data()+128,xml.data(),xml.size());
    auto config=TrophyDatabase::parse(bytes);
    if(config.count!=3 || config.parent[2]!=0 || config.bytes!=4096) return 1;
    set(100,130);
    try {TrophyDatabase::parse(bytes);return 2;} catch(const std::invalid_argument&) {}
    Ppu p(65536);p.pages.clear();p.pages.map(0,65536,7);
    p.sysutil.trophy.loaded=true;
    auto& r=p.gpr;
    auto call=[&](unsigned id,unsigned a=0,unsigned b=0,unsigned c=0,unsigned d=0) {
        r[3]=a;r[4]=b;r[5]=c;r[6]=d;r[7]=0;
        resolve_hle("sceNpTrophy",id)(p);return r[3];
    };
    if(call(0x39567781)) return 3;
    auto& db=*p.sysutil.trophy.db;
    db.sets["NPWR00001_00"]=config;
    std::memcpy(p.memory.data()+64,"NPWR00001",10);
    if(call(0xe3bf9a28,128,64,256) || call(0x1c25470d,132)) return 4;
    unsigned ctx=p.load(128),handle=p.load(132);
    if(call(0x370136fe,ctx,handle,152) || p.load(156)!=4096 ||
       call(0xb3ac3478,ctx,handle,192,208)!=0x80022904) return 5;
    p.store(512,600);p.store(516,800);
    p.lr=900;r[2]=1024;p.pc=100;
    call(0x1197b52c,ctx,handle,512,88);
    if(p.pc!=600 || r[4]!=1 || p.lr!=trophy_return_pc) return 6;
    r[3]=UINT32_MAX;resume_trophy(p);
    if(p.pc!=900 || r[3]!=0x8002290f || db.current) return 7;
    call(0x1197b52c,ctx,handle,512,88);
    for(unsigned stage:{1,5,6,7,8}) {
        if(p.pc!=600 || r[3]!=ctx || r[4]!=stage || r[6]!=3 || r[7]!=88) return 8;
        r[3]=0;resume_trophy(p);
    }
    if(db.current || r[2]!=1024 || p.pc!=900 || call(0x370136fe,ctx,handle,152) || p.load(156)) return 9;
    if(call(0x8ceedd21,ctx,handle,0,180)!=0x80022914 ||
       call(0x8ceedd21,ctx,handle,1,180) || p.load(180)!=UINT32_MAX ||
       call(0x8ceedd21,ctx,handle,1,180)!=0x80022915 ||
       call(0x8ceedd21,ctx,handle,2,180) || p.load(180)!=0) return 10;
    if(call(0xb3ac3478,ctx,handle,192,208) || p.load(192)!=7 || p.load(208)!=3) return 11;
    if(call(0x48bd97c7,handle) || call(0xb3ac3478,ctx,handle,192,208)!=0x80022910 ||
       call(0x623cd2dc,handle) || call(0x3741ecc7,ctx) || call(0xa7fabf4d)) return 12;
}
