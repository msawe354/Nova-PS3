#pragma once
#include <cstdint>
#include <functional>
namespace nova {
struct Ppu;
struct PadSample {
    uint8_t d1=0,d2=0,rx=128,ry=128,lx=128,ly=128,lt=0,rt=0;
    bool keyboard{},actuator{};
};
using PadSampler=std::function<bool(unsigned,PadSample&)>;
// Replace only sample acquisition; guest reporting and lifecycle still run
// through cellPad. An empty sampler restores native host input.
void set_pad_sampler(Ppu&,PadSampler);
uint8_t pad_axis(int16_t value,bool inverted);
}
