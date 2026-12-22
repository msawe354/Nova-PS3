#include "filesystem/VFSFileTable.hpp"
#include <iostream>
#include <stdexcept>

int main() try {
    using T=nova::DiscFileTable;
    T v;v.clear_cache();v.cache_mounted=true;
    const std::string root(T::cache_root),from=root+"/tmp",to=root+"/settings";
    const auto check=[](bool ok,const char* what){if(!ok) throw std::runtime_error(what);};
    const auto md=[&](const std::string& p){v.directories.emplace(p,T::Directory{0700,1});};
    const auto write=[&](const std::string& p,uint8_t val){
        auto b=std::make_shared<T::Buffer>();b->cache=p.starts_with(T::cache_prefix);
        b->push_back(val);v.files[p]=std::move(b);
    };
    write(from,42);write(to,9);v.slots[0].buffer=v.files.at(from);v.cache_dirty=false;
    check(!v.rename_virtual(from,to) && v.cache_dirty && !v.files.contains(from) &&
          v.files.at(to)==v.slots[0].buffer && v.files.at(to)->front()==42,"file replacement / source fd");
    write(from,7);v.cache_dirty=false;
    check(v.rename_virtual(from,to)==0x8001000a && !v.cache_dirty &&
          v.files.at(from)->front()==7 && v.files.at(to)->front()==42,"open target unchanged");
    check(!v.rename_virtual(from,from) && !v.cache_dirty,"same path");
    check(v.rename_virtual(from,root+"/../bad")==0x80010002 &&
          v.rename_virtual(from,root+"//bad")==0x80010002 &&
          v.rename_virtual(from,root+"/bad/")==0x80010002 && !v.cache_dirty,"invalid components refuse mutation");
    const auto dir=root+"/a",next=root+"/b";md(dir);md(dir+"/sub");write(dir+"/sub/f",18);md(next);
    auto held=v.files.at(dir+"/sub/f");
    check(v.rename_virtual(dir,dir+"/sub/in")==0x80010002 && !v.cache_dirty,"move into descendant");
    check(v.rename_virtual(from,dir)==0x80010012 && v.rename_virtual(dir,from)==0x8001002e,"type mismatch");
    check(!v.rename_virtual(dir,next) && !v.directories.contains(dir) && v.directories.contains(next+"/sub") &&
          v.files.at(next+"/sub/f")==held && v.directories.at(next+"/sub").mode==0700,"subtree rename");
    md(dir);v.cache_dirty=false;
    check(v.rename_virtual(dir,next)==0x80010036 && !v.cache_dirty,"nonempty target");
    check(v.rename_virtual(from,root+"/absent/target")==0x80010006 &&
          v.rename_virtual(from,"/dev_bdvd/target")==0x80010026 && !v.cache_dirty,"missing / read-only");
    const std::string game="/dev_hdd0/game/NOVA",usr=game+"/USRDIR";v.game_data.try_emplace(game);
    md(game);md(usr);write(usr+"/temp",3);
    check(v.rename_virtual(from,usr+"/other")==0x80010030 && !v.cache_dirty,"namespace boundary");
    check(!v.rename_virtual(usr+"/temp",usr+"/final") && !v.cache_dirty && v.files.at(usr+"/final")->front()==3,
          "session data does not dirty the persistent cache");
    auto deep=next+"/sub";
    for(unsigned i=0;i<3;++i) {deep+="/"+std::string(230,'x');md(deep);}
    write(deep+"/"+std::string(190,'z'),5);
    auto longdir=root+"/"+std::string(200,'y');
    check(v.rename_virtual(next,longdir)==0x80010002 && !v.cache_dirty &&
          v.directories.contains(next) && !v.directories.contains(longdir),"overlong subtree rollback");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
