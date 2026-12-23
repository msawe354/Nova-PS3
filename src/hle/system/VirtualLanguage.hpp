#pragma once
#include <array>
#include <cstddef>
#include <cstdlib>
#include <string_view>

namespace nova {
// PSL1GHT ppu/include/sysutil/sysutil.h, SYSUTIL_LANG_* (0 through 19). This is
// the virtual console's explicit selection, not the locale of the host OS.
inline unsigned guest_language() {
    constexpr std::array<std::string_view,20> codes{
        "ja","en-us","fr","es","de","it","nl","pt-pt","ru","ko",
        "zh-hant","zh-hans","fi","sv","da","no","pl","pt-br","en-gb","tr"
    };
    const auto* option=std::getenv("NOVA_LANG");
    if(!option) return 1;
    std::array<char,7> normalized{};
    const std::string_view input(option);
    if(input.empty() || input.size()>normalized.size()) return 1;
    for(std::size_t i=0;i<input.size();++i) {
        const auto c=input[i];
        normalized[i]=c>='A' && c<='Z'?char(c-'A'+'a'):c;
    }
    std::string_view tag(normalized.data(),input.size());
    if(tag=="en") tag="en-us";
    else if(tag=="pt") tag="pt-pt";
    else if(tag=="ru-ru") tag="ru";
    else if(tag=="zh-cn") tag="zh-hans";
    else if(tag=="zh-tw") tag="zh-hant";
    for(unsigned id=0;id<codes.size();++id) if(codes[id]==tag) return id;
    return 1;
}
}
