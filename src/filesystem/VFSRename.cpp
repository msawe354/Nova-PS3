#include "filesystem/VFSFileTable.hpp"
#include <string>

namespace nova {
namespace {
constexpr uint32_t invalid=0x80010002,missing=0x80010006,busy=0x8001000a,is_dir=0x80010012,
                   read_only=0x80010026,not_dir=0x8001002e,cross_device=0x80010030,not_empty=0x80010036;
bool on_disc(std::string_view p) { return p=="/dev_bdvd" || p.starts_with("/dev_bdvd/"); }
bool canonical(std::string_view p) {
    return p.starts_with('/') && p.size()<=1024 && DiscFileTable::valid_components(p.substr(1));
}
std::string_view space(const DiscFileTable& v,std::string_view p) {
    if(!v.writable_path(p)) return {};
    if(p.starts_with(DiscFileTable::cache_prefix)) return DiscFileTable::cache_root;
    constexpr std::string_view game="/dev_hdd0/game/";
    if(!p.starts_with(game)) return "/dev_hdd0";
    return p.substr(0,p.find('/',game.size()));
}
std::string parent_of(const std::string& p) {return p.substr(0,p.rfind('/'));}
template<class Map> bool has_child(const Map& m,const std::string& prefix) {
    auto i=m.lower_bound(prefix);
    return i!=m.end() && i->first.starts_with(prefix);
}
}

uint32_t DiscFileTable::rename_virtual(const std::string& from,const std::string& to) {
    if(on_disc(from) || on_disc(to)) return read_only;
    if(!canonical(from) || !canonical(to)) return invalid;
    auto src_space=space(*this,from),dst_space=space(*this,to);
    if(src_space.empty() || dst_space.empty()) return missing;
    if(src_space!=dst_space) return cross_device;
    auto sf=files.find(from),df=files.find(to);
    const bool sd=directories.contains(from),dd=directories.contains(to);
    if(sf==files.end() && !sd) return missing;
    if(from==to) return 0;
    const auto src_parent=parent_of(from),dst_parent=parent_of(to);
    if(!directories.contains(dst_parent)) return files.contains(dst_parent)?not_dir:missing;
    if(!sd) {
        if(dd) return is_dir;
        // The VFS also refuses unlink of an in-use destination. An open source
        // remains valid because its descriptor owns the shared buffer, not a name.
        if(df!=files.end() && df->second.use_count()>1) return busy;
        files.insert_or_assign(to,sf->second);
        files.erase(sf);
    } else {
        if(df!=files.end()) return not_dir;
        const auto src_prefix=from+"/",dst_prefix=to+"/";
        if(to.starts_with(src_prefix)) return invalid;
        if(dd && (has_child(directories,dst_prefix) || has_child(files,dst_prefix))) return not_empty;
        // Prepare both maps before publishing either one. Guest bytes are not
        // recopied; open files retain the same buffers. Reject overlong expanded
        // paths instead of emitting a snapshot the next launch could not read.
        decltype(directories) next_dirs;decltype(files) next_files;
        for(const auto& [key,entry]:directories) {
            if(key==to) continue; // allowed only for an empty target directory
            auto name=key==from || key.starts_with(src_prefix)?to+key.substr(from.size()):key;
            if(name.size()>1024) return invalid;
            next_dirs.emplace(std::move(name),entry);
        }
        for(const auto& [key,entry]:files) {
            auto name=key.starts_with(src_prefix)?to+key.substr(from.size()):key;
            if(name.size()>1024) return invalid;
            next_files.emplace(std::move(name),entry);
        }
        directories.swap(next_dirs);files.swap(next_files);
    }
    const auto now=std::time(nullptr);
    directories.at(src_parent).modified=now;directories.at(dst_parent).modified=now;
    if(src_space==cache_root) cache_dirty=true;
    return 0;
}
}
