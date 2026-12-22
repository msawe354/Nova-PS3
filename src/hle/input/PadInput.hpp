#pragma once
#include <cstdint>
#include <functional>
namespace nova {
struct Ppu;
struct SdlPadHost;
struct PadSample {
    uint8_t d1=0,d2=0,rx=128,ry=128,lx=128,ly=128,lt=0,rt=0;
    bool keyboard{},actuator{};
    uint32_t source_id{}; // zero for fixed native or replay sources
    uint16_t vendor{},product{}; // actual USB IDs when known; XInput does not expose them
};
struct PadDeadzone {unsigned left{},right{};};
PadDeadzone xinput_deadzone(const char* option);
void xinput_sticks(PadSample&,int16_t lx,int16_t ly,int16_t rx,int16_t ry,PadDeadzone zones);
using PadSampler=std::function<bool(unsigned,PadSample&)>;
// Replace only sample acquisition; guest reporting and lifecycle still run
// through cellPad. An empty sampler restores native host input.
void set_pad_sampler(Ppu&,PadSampler);
uint8_t pad_axis(int16_t value,bool inverted);
}
