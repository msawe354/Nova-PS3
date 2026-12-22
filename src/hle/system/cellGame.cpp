#include "hle/HLEModule.hpp"
#include "hle/storage/cellGameData.hpp"
#include <filesystem>
#include <algorithm>

namespace nova {
namespace {
constexpr uint32_t invalid=0x8002cb07,unavailable=0x8002cb04;
void check(Ppu& p) {
    auto& s=p.sysutil;
    auto& r=p.gpr;
    if(!s.disc || !s.game) {r[3]=unavailable;return;}
    if(!r[3] || !r[4]) {r[3]=invalid;return;}
    p.pages.require(r[3],4,MemoryManager::Write);
    p.pages.require(r[4],4,MemoryManager::Write);
    if(r[6]) p.pages.require(r[6],1,MemoryManager::Write);
    if(r[5]) {
        p.pages.require(r[5],12,MemoryManager::Write);
        std::error_code ec;
        auto space=std::filesystem::space(".",ec);
        if(ec) {r[3]=unavailable; return;}
        p.store(r[5],std::min<uint64_t>(INT32_MAX,space.available/1024));
        p.store(r[5]+4,UINT32_MAX);
        p.store(r[5]+8,0);
    }
    p.store(r[3],1); // disc
    p.store(r[4],0); // no patch
    if(r[6]) p.memory[r[6]]=0;
    reset_game_data_request(p);
    s.content_pending=true;
    r[3]=0;
}
void permit(Ppu& p) {
    auto& r=p.gpr;
    if(!p.sysutil.content_pending) {r[3]=unavailable;return;}
    if(permit_game_data(p)) return;
    constexpr char root[]="/dev_bdvd/PS3_GAME",user[]="/dev_bdvd/PS3_GAME/USRDIR";
    if(!r[3] || !r[4]) {r[3]=invalid;return;}
    p.pages.require(r[3],sizeof(root),MemoryManager::Write);
    p.pages.require(r[4],sizeof(user),MemoryManager::Write);
    std::memcpy(p.memory.data()+r[3],root,sizeof(root));
    std::memcpy(p.memory.data()+r[4],user,sizeof(user));
    p.sysutil.content_pending=false;
    r[3]=0;
}
// Write only ordinary translated guest memory (including mapper-backed buffers).
// A rejected request must neither enter MMIO nor leave a partially written field.
bool output(Ppu& p,uint64_t address,const void* bytes,size_t count) {
    if(!address || address>=0xe0000000) return false;
    try {
        const auto physical=p.translate(address,count,MemoryManager::Write);
        std::memcpy(p.memory.data()+physical,bytes,count);
        return true;
    } catch(const std::out_of_range&) {return false;}
}
void param_int(Ppu& p) {
    auto& r=p.gpr;
    const auto& m=p.sysutil.metadata;
    const auto id=uint32_t(r[3]);
    const auto* field=id==102?&m.parental_level:id==103?&m.resolution:id==104?&m.sound_format:nullptr;
    if(!field || !*field) {r[3]=invalid;return;}
    auto value=**field;
    if constexpr(std::endian::native==std::endian::little) value=std::byteswap(value);
    r[3]=output(p,r[4],&value,sizeof(value))?0:invalid;
}
void param(Ppu& p) {
    auto& r=p.gpr;
    const auto& m=p.sysutil.metadata;
    const auto id=uint32_t(r[3]);
    const std::string* value=nullptr;
    switch(id) {
    case 0: value=&m.title;break;
    case 100: value=&m.id;break;
    case 101: if(m.content_version) value=&*m.content_version;break;
    case 105: if(m.system_version) value=&*m.system_version;break;
    case 106: value=&m.version;break;
    }
    r[3]=value && value->size()<uint32_t(r[5]) && output(p,r[4],value->c_str(),value->size()+1)?0:invalid;
}
}
HostCall game_function(uint32_t nid) {
    extern void content_error_dialog(Ppu&);
    switch(nid) {
    case 0xb0a1f8c6:return content_error_dialog;
    case 0xf52639ea: return check;
    case 0xdb9819f3: return game_data_check;
    case 0x42a2e133: return create_game_data;
    case 0x70acec67: return permit;
    case 0x3a5d726a: return param;
    case 0xb7a45caf: return param_int;
    default: return nullptr;
    }
}
}
