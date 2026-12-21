#include "storage/trophies/TrophyDatabase.hpp"
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>
namespace nova {
namespace {
[[noreturn]] void malformed() {throw std::invalid_argument("invalid trophy metadata");}
std::string_view field(std::string_view tag,std::string_view key) {
    auto i=tag.find(key);
    if(i==tag.npos) malformed();
    tag.remove_prefix(i+key.size());
    auto end=tag.find('"');
    if(end==tag.npos || !end) malformed();
    return tag.substr(0,end);
}
int number(std::string_view s) {
    int n;
    auto end=s.data()+s.size();
    auto parsed=std::from_chars(s.data(),end,n);
    if(parsed.ec!=std::errc{} || parsed.ptr!=end) malformed();
    return n;
}
}
// Only read the plain v1 table and TROPCONF metadata. Never extract files.
TrophyDatabase::Set TrophyDatabase::parse(std::span<const uint8_t> data) {
    auto be=[&](size_t pos) {
        if(pos>data.size() || data.size()-pos<4) malformed();
        uint32_t value=0;
        for(unsigned j=0;j<4;j++) value=value*256+data[pos+j];
        return value;
    };
    auto wide=[&](size_t pos) {return uint64_t(be(pos))<<32|be(pos+4);};
    if(be(0)!=0xdca24d00 || be(4)!=1 || wide(8)!=data.size() || be(20)!=64) malformed();
    auto entries=be(16);
    if(!entries || entries>1024 || 64+entries*64>data.size()) malformed();
    std::string_view config;
    Set set;
    for(unsigned i=0;i<entries;i++) {
        auto pos=64+64*i;
        auto offset=wide(pos+32),size=wide(pos+40);
        if(offset<64+entries*64 || offset>data.size() || size>data.size()-offset) malformed();
        auto name=std::string_view(reinterpret_cast<const char*>(data.data()+pos),32);
        if(name.find('\0')==name.npos) malformed();
        set.bytes+=(size+4095)&~uint64_t(4095);
        if(name.substr(0,name.find('\0'))=="TROPCONF.SFM") {
            if(!size || size>1024*1024 || !config.empty()) malformed();
            config={reinterpret_cast<const char*>(data.data()+offset),size_t(size)};
        }
    }
    if(config.empty()) malformed();
    for(;;) {
        auto begin=config.find("<trophy ");
        if(begin==config.npos) break;
        config.remove_prefix(begin+7);
        auto end=config.find('>');
        if(end==config.npos || end>1024) malformed();
        auto tag=config.substr(0,end);
        auto id=number(field(tag," id=\""));
        auto parent=number(field(tag," pid=\""));
        auto grade=field(tag," ttype=\"");
        if(id<0 || id>=128 || set.grade[id] || parent < -1 || parent>=128 || parent==id ||
           grade.size()!=1 || std::string_view("PBGS").find(grade[0])==grade.npos) malformed();
        set.grade[id]=grade[0];
        set.parent[id]=parent;
        ++set.count;
        config.remove_prefix(end+1);
    }
    if(!set.count) malformed();
    for(unsigned i=0;i<set.count;i++) {
        auto parent=set.parent[i];
        if(!set.grade[i] || (parent>=0 && (set.grade[parent]!='P' || set.grade[i]=='P'))) malformed();
    }
    return set;
}
}
