#include "memory/GuestSpan.hpp"
#include <array>
#include <string_view>

namespace nova {
void system_param_string(Ppu& p) {
    auto& r=p.gpr;
    // Only the two fixed-size profiles declared in PSL1GHT are supported.
    // Reuse NOVA's sysutil validation failure for unsupported arguments.
    constexpr uint32_t invalid=0x8002b102;
    std::string_view value;
    uint32_t bytes{};
    switch(uint32_t(r[3])) {
    case 0x113:value="NOVA";bytes=128;break;
    case 0x131:value="Player 1";bytes=64;break;
    default:r[3]=invalid;return;
    }
    if(uint32_t(r[5])!=bytes) {r[3]=invalid;return;}
    try {
        GuestSpan<MemoryManager::Write> output(p,r[4],bytes); // validate the entire virtual range first
        std::array<uint8_t,128> image{};
        std::copy(value.begin(),value.end(),image.begin());
        size_t copied=0;
        output.write(p,[&](std::span<uint8_t> part){
            std::copy_n(image.begin()+copied,part.size(),part.begin());
            copied+=part.size();return true;
        });
        r[3]=0;
    } catch(const std::out_of_range&) {r[3]=invalid;}
}
}
