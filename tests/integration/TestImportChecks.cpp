#include "lle/HybridModuleManager.hpp"
#include <iostream>
#include <sstream>

int main() {
    using namespace nova;
    Ppu cpu(8192);
    cpu.pages.protect(4096,4096,MemoryManager::Read);
    cpu.pc=128;
    cpu.gpr[1]=128;
    cpu.gpr[2]=0x1234;
    const auto before=cpu.memory;
    HybridModuleManager modules;
    modules.bind(128,"absent",0x1234);
    modules.bind(132,"absent",0x1234);
    modules.bind(136,"sys_libc",0x2f45d39c);
    modules.bind(140,"sys_libc",0x831d70a5);
    modules.add_export("sys_libc",0x831d70a5,4096,0);
    modules.bind(4096,"absent",0x5678);
    std::ostringstream first,second;
    if(modules.check_imports(cpu,first) || modules.check_imports(cpu,second)) return 1;
    const auto text=first.str();
    if(text!=second.str() || cpu.pc!=128 || cpu.memory!=before || cpu.gpr[2]!=0x1234) return 2;
    for(auto expected:{"modules=2 imports=5 HLE=1 LLE=0 missing=2 invalid=2",
                       "missing absent NID=0x00001234 PC=0x00000080",
                       "missing absent NID=0x00001234 PC=0x00000084",
                       "invalid-export sys_libc NID=0x831d70a5 PC=0x0000008c entry=0x00001000",
                       "invalid-stub absent NID=0x00005678 PC=0x00001000"}) {
        if(!text.contains(expected)) {std::cerr<<text;return 3;}
    }
    try { modules.invoke(cpu); return 4; }
    catch(const std::runtime_error& e) {
        if(!std::string_view(e.what()).contains("unresolved import absent NID=0x00001234")) return 5;
    }
    // The same two sites must now both use the guest export.
    modules.add_export("absent",0x1234,512,0x123);
    std::ostringstream updated;
    if(modules.check_imports(cpu,updated) ||
       !updated.str().contains("HLE=1 LLE=2 missing=0 invalid=2")) return 6;
    if(!modules.invoke(cpu) || cpu.pc!=512 || cpu.gpr[2]!=0x123) return 7;
}
