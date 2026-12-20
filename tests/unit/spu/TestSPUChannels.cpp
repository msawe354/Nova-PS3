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
    nova::Spu dma;
    auto channel=[&](unsigned code,unsigned ch,uint32_t value=0) {
        dma.reg[7][0]=value;
        uint32_t op=(code<<21)|(ch<<7)|7;
        for(unsigned i=0;i<4;i++) dma.ls[dma.pc+i]=op>>(24-8*i);
        dma.step(&cpu);
        return dma.reg[7][0];
    };
    auto write=[&](unsigned ch,uint32_t v){channel(0x10d,ch,v);};
    cpu.store(260,0x11223344);
    write(16,516); write(17,0); write(18,260); write(19,4); write(20,3);
    write(21,0x40);
    if(dma.word(516)!=0x11223344) return 14;
    write(18,276); write(21,0x22);
    if(cpu.load(276)!=0x11223344) return 15;
    write(22,8); write(23,2);
    if(channel(0xf,24)!=1 || channel(0xd,24)!=8 || channel(0xf,24)) return 16;
    auto pc=dma.pc;
    channel(0xd,24);
    if(!dma.waiting || dma.pc!=pc) return 17;
    try { dma.transfer(nova::Spu::Dma::Put,cpu,260,512,4);return 18; }
    catch(const std::out_of_range&) {}
    dma.pc=160;
    write(1,0x20);
    write(7,0);
    if(channel(0xd,11)!=0x20) return 19;
    auto until=nova::timebase()+80000;
    while(!channel(0xf,0) && nova::timebase()<until) dma.pc=168;
    if(channel(0xd,0)!=0x20 || dma.waiting) return 20;
    write(2,0x20);
    if(channel(0xf,0)) return 21;
    dma.pc=0;
    write(16,512); write(18,256); write(19,128);
    write(21,0xd0);
    if(channel(0xd,27)!=4 || dma.word(516)!=0x11223344) return 22;
    cpu.store(264,cpu.load(264)); // same-value write still invalidates
    dma.ls[516]=0x55;
    write(21,0xb4);
    if(channel(0xd,27)!=1 || cpu.load(260)!=0x11223344) return 23;
    cpu.pc=0;
    cpu.gpr[6]=260;
    cpu.store(0,(31u<<26)|(3<<21)|(6<<11)|(20<<1));
    cpu.store(4,(31u<<26)|(3<<21)|(6<<11)|(150<<1)|1);
    cpu.step();
    if(cpu.gpr[3]!=0x11223344) return 24;
    write(21,0xd0);
    dma.ls[516]=0x55;
    write(21,0xb4);
    cpu.step();
    if(channel(0xd,27)!=0 || cpu.cr>>28 || cpu.load(260)!=0x55223344) return 25;
    cpu.pc=0;cpu.step();
    cpu.store(384,42);
    cpu.gpr[3]=99;cpu.step();
    if(cpu.cr>>28!=2 || cpu.load(260)!=99) return 26;
    if(channel(0xd,13)!=0 || channel(0xf,13)!=1) return 27;
    write(14,0x40047);
    if(channel(0xd,15)!=0x44) return 28;
    nova::Spu interrupt;
    cpu.store(0,(0x1aau<<21)|(0x20u<<14)); // iretd
    cpu.store(4,(0x1a8u<<21)|(0x10u<<14)|(3u<<7)); // bie r3
    interrupt.transfer(nova::Spu::Dma::Get,cpu,0,0,16);
    interrupt.pc=4;
    interrupt.reg[3][0]=80;
    interrupt.step();
    if(!interrupt.interrupts_enabled || interrupt.pc!=80) return 29;
    interrupt.events=interrupt.event_mask=1;
    interrupt.step();
    if(interrupt.interrupts_enabled || interrupt.srr0!=80 || interrupt.pc!=80) return 30;
}
