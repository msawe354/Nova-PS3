#include "loader/elf/ELFLoader.hpp"
#include "loader/self/SELFHeader.hpp"
#include <fstream>

int main() {
    nova::Ppu image(144);
    image.store(0,0x7f454c46);
    image.store(4,0x02020100);
    image.store(16,0x00020015);
    image.store(20,1);
    image.store(28,0x10000);
    image.store(36,64);
    image.store(52,0x00400038);
    image.store(56,0x00010000);
    image.store(64,1);
    image.store(68,5);
    image.store(76,128);
    image.store(84,0x10000);
    image.store(100,16);
    image.store(108,32);
    image.store(128,0x38600028);
    image.store(132,0x38630002);
    image.store(136,0x39600003);
    image.store(140,0x44000002);
    auto cpu=nova::load_elf(image.memory);
    {
        auto descriptor=image;
        descriptor.store(4,0x02020166);
        descriptor.store(128,0x10008);
        descriptor.store(132,0x9000);
        auto p=nova::load_elf(descriptor.memory);
        if(p.pc!=0x10008 || p.gpr[2]!=0x9000 || p.gpr[3]!=1 || p.gpr[1]%16) return 9;
        if(p.load(p.load(p.gpr[4]+4))!=0x2f646576) return 10;
        if(nova::execute(p,2)!=1) return 11;
    }
    nova::Ppu self(416);
    self.store(0,0x53434500); self.store(4,2); self.store(8,0x80000001);
    self.store(20,272); self.store(28,144);
    self.store(52,112); self.store(60,176); self.store(76,232);
    self.store(236,400); self.store(244,16); self.store(248,1);
    std::copy_n(image.memory.begin(),120,self.memory.begin()+112);
    std::copy_n(image.memory.begin()+128,16,self.memory.begin()+400);
    auto wrapped=nova::load_elf(nova::Self(self.memory).unpack());
    if(nova::execute(wrapped,4)!=42) return 4;
    std::ofstream("nova-demo.self",std::ios::binary).write(
        reinterpret_cast<char*>(self.memory.data()),self.memory.size());
    self.store(260,1);
    try { nova::Self(self.memory).unpack(); return 5; } catch(const std::runtime_error&) {}
    self.memory.resize(399);
    try { nova::Self bad(self.memory); return 6; } catch(const std::runtime_error&) {}
    if(cpu.load(0x10010)!=0 || nova::execute(cpu,4)!=42) return 1;
    nova::Ppu k(32);
    k.store(0,0x39600001);
    k.store(4,0x44000002);
    k.store(8,0x39600029);
    k.store(12,0x44000002);
    if(nova::execute(k,4)!=1 || k.pc!=16) return 7;
    k.store(16,0x44000002);
    k.gpr[11]=0xffff;
    try { nova::execute(k,1); return 8; } catch(const std::runtime_error&) {}
    std::ofstream("nova-demo.elf",std::ios::binary).write(
        reinterpret_cast<char*>(image.memory.data()),image.memory.size());
    image.store(76,0xffffffff);
    try { nova::load_elf(image.memory); return 2; } catch(const std::runtime_error&) {}
    image.store(76,128);
    image.store(68,4);
    try { nova::load_elf(image.memory); return 3; } catch(const std::runtime_error&) {}
}
