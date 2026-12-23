#include "filesystem/devices/DevBDVD.hpp"
#include "hle/HLEModule.hpp"
#include "kernel/LV2Kernel.hpp"
#include "../fixtures/SFO.hpp"
#include <chrono>
#include <iostream>

namespace {
constexpr unsigned file_size=8*1024*1024, buffer=65536, result=0x100, path_addr=0x200;
constexpr auto host_resource="stream-disc-fixture/PS3_GAME/USRDIR/stream.bin";
constexpr auto guest_resource="/dev_bdvd/PS3_GAME/USRDIR/stream.bin";
void check(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}
uint8_t sample(unsigned pos) {return uint8_t((pos^(pos>>7)^(pos>>16))%251);}
}

int main(int argc,char** argv) try {
    const bool benchmark=argc==2 && std::string_view(argv[1])=="--bench";
    std::filesystem::create_directories("stream-disc-fixture/PS3_GAME/USRDIR");
    const auto sfo=sample_sfo();
    std::ofstream("stream-disc-fixture/PS3_GAME/PARAM.SFO",std::ios::binary)
        .write(reinterpret_cast<const char*>(sfo.data()),sfo.size());
    {
        std::ofstream out(host_resource,std::ios::binary);
        std::array<uint8_t,8192> block;
        for(unsigned base=0;base<file_size;base+=block.size()) {
            for(unsigned i=0;i<block.size();++i) block[i]=sample(base+i);
            out.write(reinterpret_cast<const char*>(block.data()),block.size());
        }
        out.close();
        check(bool(out),"fixture data write failed");
    }

    nova::Ppu p(2*65536);
    p.sysutil.disc=std::make_shared<nova::Bdvd>("stream-disc-fixture");
    std::memcpy(p.memory.data()+path_addr,guest_resource,std::strlen(guest_resource)+1);
    auto& r=p.gpr;
    nova::Lv2 lv2;
    const auto call=[&](unsigned op,uint64_t a,uint64_t b=0,uint64_t c=0,uint64_t d=0) {
        r[11]=op;r[3]=a;r[4]=b;r[5]=c;r[6]=d;
        lv2.dispatch(p);
        return r[3];
    };
    r[3]=path_addr;r[4]=0;r[5]=result;
    nova::resolve_hle("cellFs",0x718bf5f8)(p);
    check(!r[3],"cellFsOpen failed");
    const auto fd=p.load(result);
    const auto verify=[&](unsigned pos,unsigned length) {
        for(unsigned i=0;i<length;++i) check(p.memory[buffer+i]==sample(pos+i),"stream payload mismatch");
    };
    const auto read=[&](unsigned bytes,unsigned expected) {
        check(!call(802,fd,buffer,bytes,result),"LV2 read failed");
        check(!p.load(result) && p.load(result+4)==expected,"wrong guest byte count");
    };
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    for(unsigned pos=0;pos<file_size;pos+=2048) {
        read(2048,2048);
        if(!benchmark || pos==0 || pos==file_size-2048) verify(pos,2048);
    }
    if(benchmark) {
        std::cout<<"4096 reads of 2048 bytes: "
                 <<std::chrono::duration<double,std::milli>(Clock::now()-start).count()<<" ms\n";
    } else {
        read(32,0);
        check(!call(818,fd,-1536,2,result) && p.load(result+4)==file_size-1536,
              "seek from end failed");
        read(2048,1536);verify(file_size-1536,1536);
        read(1,0);
        check(!call(818,fd,8191,0,result) && p.load(result+4)==8191,"seek from start failed");
        check(call(802,fd,2*65536-2,32,result)==0x8001000d,"invalid buffer accepted");
        const auto at=nova::resolve_hle("sys_fs",0x0d5b4a14);
        check(at!=nullptr,"missing positioned read import");
        const auto positional=[&](uint32_t pos,unsigned bytes,unsigned expected) {
            r[3]=fd;r[4]=pos;r[5]=buffer;r[6]=bytes;r[7]=result;at(p);
            check(!r[3] && !p.load(result) && p.load(result+4)==expected,"wrong positioned count");
            verify(pos,expected);
        };
        positional(127,47,47);
        positional(file_size-3,19,3);
        positional(file_size,8,0);
        // The underlying host stream moved to EOF, but the sequential fd did not.
        read(8192,8192);verify(8191,8192);
        check(call(803,fd,buffer,32,result)==0x8001002a,"read-only file accepted a write");
        check(!call(818,fd,-4096,1,result) && p.load(result+4)==12287,"relative seek failed");
        read(2048,2048);verify(12287,2048);
    }
    check(!call(804,fd),"close failed");
    check(call(802,fd,buffer,32,result)==0x8001002a,"closed descriptor still accepted reads");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
