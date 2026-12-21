#pragma once
#include <array>
#include <bitset>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <cstdint>

namespace nova {
struct Ppu;
inline constexpr uint64_t trophy_return_pc=0xffffffec;
struct TrophyDatabase {
    struct Set {
        std::array<int,128> parent{};
        std::array<char,128> grade{};
        std::bitset<128> earned;
        unsigned count{};
        uint64_t bytes{};
        bool installed{};
    };
    struct Registration {
        uint32_t thread,context,handle,cb,data,stage;
        uint64_t lr,toc,sp;
    };
    std::optional<Registration> current;
    std::map<std::string,Set> sets;
    std::map<uint32_t,std::string> contexts;
    std::set<uint32_t> aborted;
    static Set parse(std::span<const uint8_t> data);
};
void resume_trophy(Ppu&);
}
