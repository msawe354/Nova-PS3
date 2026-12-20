#pragma once
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace nova {
// One scheduler wait tick or one retired PPU instruction spends one unit.
// Keep standalone ELF runs independent of disc profiling settings.
inline unsigned disc_budget(const char* value=std::getenv("NOVA_DISC_BUDGET")) {
    if(!value) return 100'000'000;
    std::string_view text(value);
    unsigned n{};
    const auto end=text.data()+text.size();
    auto parsed=std::from_chars(text.data(),end,n);
    if(parsed.ec!=std::errc{} || parsed.ptr!=end || !n || n>1'000'000'000)
        throw std::invalid_argument("NOVA_DISC_BUDGET must be an integer in 1..1000000000");
    return n;
}
}
