#include "core/Emulator.hpp"
#include <algorithm>
#include <iostream>

// Original black-box smoke: only successful documented-size calls to the public
// PSL1GHT sysUtilGetSystemParamString ABI (ppu/include/sysutil/sysutil.h and
// ppu/sprx/libsysutil/exports.h at revision 8dbf1bf917e7). The local NOVA
// profile should be nonempty; there is no dependence on a host name or account.
int main() try {
    constexpr unsigned nid=0x938013a0, stub=0x300, out=0x501, guard=0xa5;
    if(!nova::resolve_hle("cellSysutil",nid)) {
        std::cerr<<"open profile string import absent\n";
        return 1;
    }
    for(auto [id,capacity]:{std::pair{0x113u,128u},std::pair{0x131u,64u}}) {
        nova::Ppu p(8192); nova::HybridModuleManager modules;
        p.gpr[1]=0x1800;
        modules.bind(stub,"cellSysutil",nid);
        p.store(stub,0x4e800020);
        std::fill(p.memory.begin()+out-1,p.memory.begin()+out+capacity+1,guard);
        // The guest invokes the registered import, then exits with its return value.
        p.store(0x40,0x38600000|id);        // li r3,id
        p.store(0x44,0x38800000|out);       // li r4,out
        p.store(0x48,0x38a00000|capacity);  // li r5,documented capacity
        p.store(0x4c,0x48000001|(stub-0x4c)); // bl import
        p.store(0x50,0x39600003);p.store(0x54,0x44000002);
        p.pc=0x40;
        if(nova::execute(p,32,&modules)!=0) return 2;
        const auto first=p.memory.begin()+out, end=first+capacity;
        const auto nul=std::find(first,end,0);
        if(nul==end || nul==first || std::find(first,nul,guard)!=nul) return 3;
        if(*(first-1)!=guard || *end!=guard) return 4;
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 5;}
