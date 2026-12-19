#pragma once
#include <array>
#include <cstdint>
#include <deque>
namespace nova {
struct AudioContext {
    struct Port {
        uint32_t base{},channels{},blocks{},bytes{};
        float level{1.f};
    };
    bool loaded{},initialized{};
    std::array<Port,8> ports{};
};
struct SysutilContext {
    AudioContext audio;
    bool loaded=false;
    bool io=false;
    unsigned ports=0;
    struct Slot { uint32_t descriptor{},data{}; };
    struct Event { uint64_t status,param; unsigned next=0; };
    std::array<Slot,4> callbacks{};
    std::deque<Event> pending;
};
}
