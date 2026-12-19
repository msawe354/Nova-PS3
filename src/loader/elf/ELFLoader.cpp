#include "loader/elf/ELFLoader.hpp"

namespace nova {
Ppu load_elf(std::span<const std::uint8_t> image, HybridModuleManager* modules) {
    using U=std::uint64_t;
    auto field=[&](U off,unsigned bytes) {
        if(off>image.size() || bytes>image.size()-off) throw std::runtime_error("truncated ELF");
        U result=0;
        for(unsigned i=0;i<bytes;++i) result=result*256+image[off+i];
        return result;
    };
    if(field(0,7)!=0x7f454c46020201ULL || field(16,2)!=2 || field(18,2)!=21 ||
       field(20,4)!=1 || field(52,2)!=64 || field(54,2)!=56)
        throw std::runtime_error("expected ELF64 BE PPC64 executable");
    const U start=field(24,8), table=field(32,8), count=field(56,2);
    if(start%4 || count>128 || table>image.size() || count*56>image.size()-table)
        throw std::runtime_error("invalid program table");
    Ppu cpu(64*1024*1024);
    cpu.pages.clear();
    bool entry=false;
    std::vector<std::pair<U,U>> ranges;
    for(U i=0;i<count;i++) {
        const U h=table+56*i;
        if(field(h,4)==2 || field(h,4)==3) throw std::runtime_error("dynamic ELF unsupported");
        if(field(h,4)!=1) continue;
        U pos=field(h+8,8), addr=field(h+16,8), length=field(h+32,8), size=field(h+40,8);
        if(length>size || pos>image.size() || length>image.size()-pos ||
           addr>cpu.memory.size() || size>cpu.memory.size()-addr)
            throw std::runtime_error("invalid PT_LOAD segment");
        for(auto [a,b]:ranges)
            if(addr<b && addr+size>a) throw std::runtime_error("overlapping segments");
        cpu.pages.map(addr,size,field(h+4,4)&7);
        ranges.emplace_back(addr,addr+size);
        std::copy_n(image.data()+pos,length,cpu.memory.data()+addr);
        if((field(h+4,4)&1) && start>=addr && start-addr+4<=length) entry=true;
    }
    if(!entry) throw std::runtime_error("entry outside executable segment");
    if(modules) {
        HybridModuleManager staged;
        for(U i=0;i<count;++i) {
            U h=table+i*56;
            if(field(h,4)!=0x60000002) continue;
            U addr=field(h+16,8);
            if(addr>UINT32_MAX || field(h+40,8)<32) throw std::runtime_error("PRX parameter range");
            staged.read_parameters(cpu,addr);
        }
        *modules=std::move(staged);
    }
    cpu.pc=start;
    return cpu;
}

}
