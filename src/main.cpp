#include "ppu.hpp"
#include <iostream>

int main() {
    nova::Ppu cpu(256);
    // li r3,40 | addi r3,r3,2 | stw r3,128(0) | lwz r4,128(0)
    constexpr unsigned program[] = {0x38600028, 0x38630002, 0x90600080, 0x80800080};
    unsigned address = 0;
    for (auto op : program) {
        cpu.store(address, op);
        address += 4;
    }
    for (unsigned i = 0; i < 4; ++i) cpu.step();
    std::cout << "NOVA PS3 | PPU demo | r4 = " << cpu.gpr[4] << '\n';
    return cpu.gpr[4] == 42 ? 0 : 1;
}
