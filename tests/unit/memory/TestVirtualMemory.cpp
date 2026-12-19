#include "kernel/LV2Kernel.hpp"
int main() {
    nova::Ppu cpu(3*65536);
    cpu.pages.clear();
    cpu.pages.map(0,4096,6);
    cpu.pages.map(65536,16,5);
    nova::Lv2 kernel;
    auto call=[&](unsigned nr,unsigned a,unsigned out=128) {
        auto& r=cpu.gpr;
        r[11]=nr; r[3]=a; r[4]=0x200; r[5]=out;
        kernel.dispatch(cpu);
        return r[3];
    };
    if(call(352,64) || cpu.load(64)!=3*65536 || cpu.load(68)!=65536) return 8;
    if(!call(348,65536,65536) || !call(348,1)) return 1;
    if(call(348,65536) || cpu.load(128)!=131072) return 2;
    if(!call(348,65536)) return 3;
    if(call(352,64) || cpu.load(68)) return 9;
    auto ptr=cpu.load(128);
    if(cpu.pages.release(ptr)) return 10;
    cpu.store(ptr,127);
    if(cpu.pages.allows(ptr,4,nova::MemoryManager::Execute)) return 4;
    if(call(349,ptr) || !call(349,ptr)) return 5;
    if(cpu.pages.allows(ptr,1,nova::MemoryManager::Read)) return 6;
    if(call(348,65536) || cpu.load(ptr)!=0) return 7;
}
