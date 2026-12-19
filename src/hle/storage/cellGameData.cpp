#include "hle/storage/cellGameData.hpp"
#include "filesystem/VFSFileTable.hpp"
#include <stdexcept>

namespace nova {
namespace {
constexpr uint32_t invalid=0x8002cb07, unavailable=0x8002cb04;
constexpr std::string_view prefix="/dev_hdd0/game/";

std::optional<std::string> field(Ppu& p,uint64_t address,unsigned limit) {
    if(!address) return {};
    std::string value;
    for(unsigned i=0;i<limit;++i) {
        if(!p.pages.allows(address+i,1,MemoryManager::Read)) return {};
        auto c=p.memory[address+i];
        if(!c) return value;
        value.push_back(char(c));
    }
    return {};
}

bool valid_id(std::string_view id) {
    return !id.empty() && id.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos;
}

bool output_paths(Ppu& p,const std::string& root,uint64_t content,uint64_t user) {
    const auto usrdir=root+"/USRDIR";
    if(!content || !user || !p.pages.allows(content,root.size()+1,MemoryManager::Write) ||
       !p.pages.allows(user,usrdir.size()+1,MemoryManager::Write)) return false;
    auto dst=p.translate(content,root.size()+1,MemoryManager::Write);
    auto sub=p.translate(user,usrdir.size()+1,MemoryManager::Write);
    std::memcpy(p.memory.data()+dst,root.c_str(),root.size()+1);
    std::memcpy(p.memory.data()+sub,usrdir.c_str(),usrdir.size()+1);
    return true;
}
}

void reset_game_data_request(Ppu& p) {
    p.sysutil.content_pending=false;
    if(auto& table=p.sysutil.files) table->pending_game.clear();
}

void game_data_check(Ppu& p) {
    auto& s=p.sysutil;
    auto& r=p.gpr;
    if(!s.game || !s.disc || s.content_pending) {r[3]=unavailable;return;}
    if(r[3]!=3) throw std::runtime_error("unsupported cellGameDataCheck type "+std::to_string(r[3]));
    auto id=field(p,r[4],32);
    if(!id || !valid_id(*id) || (r[5] && !p.pages.allows(r[5],12,MemoryManager::Write))) {
        r[3]=invalid;
        return;
    }
    if(!s.files) s.files=std::make_shared<DiscFileTable>();
    auto& table=*s.files;
    auto root=std::string(prefix)+*id;
    const bool exists=table.game_data.contains(root);
    if(r[5]) {
        uint64_t used=0,game=0;
        const auto directory=root+"/";
        for(const auto& [path,buffer]:table.files) {
            used+=buffer->size();
            if(path.starts_with(directory)) game+=buffer->size();
        }
        p.store(r[5],((64ull<<20)-used)/1024);
        p.store(r[5]+4,(game+1023)/1024);
        p.store(r[5]+8,0);
    }
    table.pending_game=root;
    s.content_pending=true;
    r[3]=exists?0:2;
}

void create_game_data(Ppu& p) {
    auto& s=p.sysutil;
    auto& r=p.gpr;
    if(!s.game || !s.content_pending || !s.files || s.files->pending_game.empty()) {
        r[3]=unavailable;
        return;
    }
    auto& table=*s.files;
    const auto& root=table.pending_game;
    if(table.game_data.contains(root) || table.game_data.size()>=128) {r[3]=unavailable;return;}
    if(!r[3] || !p.pages.allows(r[3],212,MemoryManager::Read)) {r[3]=invalid;return;}
    auto title=field(p,r[3],128), id=field(p,r[3]+128,10), version=field(p,r[3]+140,6);
    if(!title || !id || !valid_id(*id) || !version || !output_paths(p,root,r[4],r[5])) {
        r[3]=invalid;
        return;
    }
    table.game_data.emplace(root,SFOMetadata{*title,*id,*version});
    const DiscFileTable::Directory dir{0700,std::time(nullptr)};
    table.directories.emplace(root,dir);
    table.directories.emplace(root+"/USRDIR",dir);
    r[3]=0;
}

bool permit_game_data(Ppu& p) {
    auto& table=p.sysutil.files;
    if(!table || table->pending_game.empty()) return false;
    auto& r=p.gpr;
    const auto& root=table->pending_game;
    if(!table->game_data.contains(root)) {
        if(r[3] && r[4] && p.pages.allows(r[3],1,MemoryManager::Write) &&
            p.pages.allows(r[4],1,MemoryManager::Write)) {
            p.memory[p.translate(r[3],1,MemoryManager::Write)]=0;
            p.memory[p.translate(r[4],1,MemoryManager::Write)]=0;
        } else {r[3]=invalid;return true;}
    } else if(!output_paths(p,root,r[3],r[4])) {r[3]=invalid;return true;}
    reset_game_data_request(p);
    r[3]=0;
    return true;
}
}
