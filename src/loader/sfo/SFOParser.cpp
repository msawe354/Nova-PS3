#include "loader/sfo/SFOMetadata.hpp"
#include <stdexcept>
#include <algorithm>

namespace nova {
SFOMetadata parse_sfo(std::span<const std::uint8_t> data) {
    auto fail=[] { throw std::runtime_error("invalid PARAM.SFO"); };
    auto le=[&](size_t p,unsigned n=4) {
        if(p>data.size() || n>data.size()-p) fail();
        unsigned v=0;
        while(n) v=(v<<8)|data[p+--n];
        return v;
    };
    if(le(0)!=0x46535000 || le(4)!=0x101) fail();
    const size_t keys=le(8), values=le(12), count=le(16);
    if(keys<20 || keys>values || values>data.size() || count>(keys-20)/16) fail();
    auto str=[&](size_t p,size_t end) {
        if(p>=end || end>data.size()) fail();
        auto zero=std::find(data.begin()+p,data.begin()+end,0);
        if(zero==data.begin()+end) fail();
        return std::string(data.begin()+p,zero);
    };
    SFOMetadata meta;
    for(size_t i=0;i<count;++i) {
        size_t p=20+16*i, len=le(p+4), capacity=le(p+8), offset=le(p+12);
        if(offset>data.size()-values || len>capacity || capacity>data.size()-values-offset) fail();
        auto key=str(keys+le(p,2),values);
        auto* dest=key=="TITLE"?&meta.title:key=="TITLE_ID"?&meta.id:key=="APP_VER"?&meta.version:nullptr;
        if(!dest) continue;
        if(le(p+2,2)!=0x204 || !dest->empty()) fail();
        *dest=str(values+offset,values+offset+len);
    }
    if(meta.title.empty() || meta.id.empty()) fail();
    return meta;
}
}
