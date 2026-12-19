#include "rsx/fifo/FIFOParser.hpp"
int main() {
    auto cpu=nova::rsx::clear_program();
    unsigned calls=0, color=0;
    auto clear=[&](unsigned value){ ++calls; color=value; };
    nova::rsx::drain(cpu,128,140,clear);
    if(calls!=1 || color!=0xff285ac0u) return 1;
    try { nova::rsx::drain(cpu,128,136,clear); return 2; }
    catch(const std::runtime_error&) {}
    cpu.store(136,1);
    try { nova::rsx::drain(cpu,128,140,clear); return 3; }
    catch(const std::runtime_error&) {}
    return calls!=1;
}
