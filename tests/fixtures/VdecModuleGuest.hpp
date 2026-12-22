#pragma once
#include "loader/elf/ELFLoader.hpp"
#include "hle/HLEModule.hpp"
#include <array>

namespace vdec_test {
// A tiny original ELF loads exactly one optional video module through its real
// PPU cellSysmodule imports. The caller gets the same live PPU/loaded module.
inline nova::Ppu load_video_module(unsigned index) {
    if(index>1)throw std::invalid_argument("unsupported fixture module");
    constexpr unsigned entry=0x800,fail=0xa00,proc=0x400,imports=0x440,name=0x480;
    constexpr unsigned ids=0x500,table=0x520,stubs=0x540;
    nova::Ppu image(4096);
    image.store(0,0x7f454c46);image.store(4,0x02020100);image.store(16,0x00020015);
    image.store(20,1);image.store(28,entry);image.store(36,64);image.store(52,0x00400038);
    image.store(56,0x00020000);image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,131072);
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);image.store(proc+24,imports);image.store(proc+28,imports+44);
    image.store(imports,0x2c000001);image.store(imports+4,2);image.store(imports+16,name);
    image.store(imports+20,ids);image.store(imports+24,table);
    std::memcpy(image.memory.data()+name,"cellSysmodule",14);
    image.store(ids,0x32267a31);image.store(ids+4,0x5a59e258);
    for(unsigned i=0;i<2;++i){image.store(table+i*4,stubs+i*4);image.store(stubs+i*4,0x4e800020);}
    unsigned pc=entry;
    auto emit=[&](uint32_t word){image.store(pc,word);pc+=4;};
    auto call=[&](unsigned i){emit(0x38600000|(0x24+index));emit(0x48000001|((stubs+4*i-pc)&0x03fffffc));};
    auto expect=[&](uint32_t value){emit(0x3ce00000|(value>>16));emit(0x60e70000|(value&65535));
        emit(0x7c033800);emit(0x40820000|((fail-pc)&0xfffc));};
    auto quit=[&](unsigned n){emit(0x38600000|n);emit(0x39600003);emit(0x44000002);};
    call(1);expect(0x80012003);call(0);expect(0);call(0);expect(0x80012001);call(1);expect(0);
    quit(42);pc=fail;quit(9);
    nova::HybridModuleManager modules;auto p=nova::load_elf(image.memory,&modules);
    if(nova::execute(p,100000,&modules)!=42 || !p.sysutil.video[index] || p.sysutil.video[1-index])
        throw std::runtime_error("guest native module load failed");
    return p;
}
}
