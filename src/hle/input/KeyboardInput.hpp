#pragma once
#include <array>
#include <bitset>
#include <cstdint>
#include <functional>
namespace nova {
// USB HID usage IDs. A provider exposes only the guest's focused input surface.
struct KeyboardSample {
    std::bitset<128> down;
    uint8_t modifiers{},led{};
};
using KeyboardSampler=std::function<bool(unsigned,KeyboardSample&)>;
struct KeyboardState {
    unsigned ports{};
    struct Port {KeyboardSample previous;bool ascii=true;};
    std::array<Port,7> data{};
};
}
