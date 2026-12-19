#include "kernel/LV2Kernel.hpp"
int main() {
    nova::Ppu cpu(1024);
    nova::Lv2 kernel;
    auto syscall=[&](unsigned nr,unsigned a,unsigned b) {
        cpu.gpr[11]=nr; cpu.gpr[3]=a; cpu.gpr[4]=b;
        kernel.dispatch(cpu);
        return cpu.gpr[3];
    };
    if(!syscall(169,7,0) || syscall(169,6,1) || !syscall(169,6,1)) return 1;
    if(syscall(160,64,0) || cpu.load(64) || !syscall(160,68,0)) return 2;
    auto& s=*kernel.raw[0];
    cpu.store(0,(0xdu<<21)|(29<<7)|1); // read inbox
    cpu.store(4,(0xc0u<<21)|(1<<14)|(1<<7)|2); // double
    cpu.store(8,(0x10du<<21)|(30<<7)|2);
    cpu.store(12,(0x10du<<21)|(30<<7)|1);
    cpu.store(16,0x1c000000|(1023<<14)|(1<<7)|1); // ai -1
    cpu.store(20,(0x108u<<21)|(65535<<7)|1); // brnz -4
    s.transfer(nova::Spu::Dma::Get,cpu,0,0,32);
    s.step();
    if(!s.waiting || s.pc || !s.send(3)) return 3;
    for(int i=0;i<4;i++) s.step();
    if(!s.waiting || s.pc!=12 || !syscall(163,0,1023)) return 4;
    if(syscall(163,0,128) || cpu.load(128)!=6 || !syscall(163,0,128)) return 5;
    for(int i=0;i<8;i++) s.step();
    if(!s.stopped || s.reg[1][0] || syscall(163,0,128) || cpu.load(128)!=3) return 6;
    if(syscall(161,0,0) || !syscall(161,0,0) || syscall(160,64,0)) return 7;
    if(kernel.raw[0]->word(0) || kernel.raw[0]->stopped) return 8;
    constexpr uint32_t ls=0xe0000000,mmio=ls+0x40000;
    cpu.store(ls,(0xdu<<21)|(29<<7)|1);
    cpu.store(ls+4,(0x10du<<21)|(28<<7)|1);
    cpu.store(ls+8,0x123);
    cpu.store(mmio+0x4034,0);
    cpu.store(mmio+0x401c,1);
    kernel.raw[0]->tick();
    if(cpu.load(mmio+0x4034) || cpu.load(mmio+0x4024)!=1) return 9;
    cpu.store(mmio+0x400c,0x12345678);
    if(cpu.load(mmio+0x4014)!=0x300) return 10;
    for(int i=0;i<3;i++) kernel.raw[0]->tick();
    if(cpu.load(mmio+0x4024)!=0x01230002 || cpu.load(mmio+0x4014)!=0x401 ||
       cpu.load(mmio+0x4004)!=0x12345678 || cpu.load(mmio+0x4014)!=0x400) return 11;
    if(syscall(161,0,0)) return 12;
    try {cpu.load(ls); return 13;} catch(const std::out_of_range&) {}
}
