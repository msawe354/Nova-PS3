#include "elf.hpp"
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
    image.store(136,0x39600001);
    image.store(140,0x44000002);
    auto cpu=nova::load_elf(image.memory);
    if(cpu.load(0x10010)!=0 || nova::execute(cpu,4)!=42) return 1;
    std::ofstream("nova-demo.elf",std::ios::binary).write(
        reinterpret_cast<char*>(image.memory.data()),image.memory.size());
    image.store(76,0xffffffff);
    try { nova::load_elf(image.memory); return 2; } catch(const std::runtime_error&) {}
    image.store(76,128);
    image.store(68,4);
    try { nova::load_elf(image.memory); return 3; } catch(const std::runtime_error&) {}
}
