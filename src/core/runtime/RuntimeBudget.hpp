#pragma once
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace nova {
// One scheduler wait tick or one retired PPU instruction spends one unit.
// Keep standalone ELF runs independent of disc profiling settings.
inline unsigned parse_budget(const char* value,const char* error) {
    std::string_view text(value);
    unsigned n{};
    const auto end=text.data()+text.size();
    auto parsed=std::from_chars(text.data(),end,n);
    if(parsed.ec!=std::errc{} || parsed.ptr!=end || !n || n>1'000'000'000)
        throw std::invalid_argument(error);
    return n;
}
inline unsigned disc_budget(const char* value=std::getenv("NOVA_DISC_BUDGET")) {
    return value?parse_budget(value,"NOVA_DISC_BUDGET must be an integer in 1..1000000000"):100'000'000;
}
inline unsigned elf_budget(const char* value=std::getenv("NOVA_ELF_BUDGET")) {
    return value?parse_budget(value,"NOVA_ELF_BUDGET must be an integer in 1..1000000000"):1'000'000;
}
}
