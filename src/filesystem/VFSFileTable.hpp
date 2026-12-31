#pragma once
#include "loader/sfo/SFOMetadata.hpp"
#include <array>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace nova {
struct DiscFileTable {
    static constexpr std::string_view cache_root="/dev_hdd1/cache";
    static constexpr std::string_view cache_prefix="/dev_hdd1/cache/";
    static bool valid_components(std::string_view path) {
        for(;;) {
            auto slash=path.find('/');
            auto leaf=path.substr(0,slash);
            if(leaf.empty() || leaf.size()>255 || leaf=="." || leaf==".." ||
               leaf.find('\\')!=leaf.npos || leaf.find('\0')!=leaf.npos) return false;
            if(slash==path.npos) return true;
            path.remove_prefix(slash+1);
        }
    }
    static bool cache_path(std::string_view path) {
        return path.starts_with(cache_prefix) && path.size()<=1024 && valid_components(path.substr(cache_prefix.size()));
    }
    struct Buffer : std::vector<uint8_t> {
        bool cache{};
        uint32_t mode=0666;
        std::time_t modified=std::time(nullptr);
    };
    struct File {
        using Entries=std::vector<std::pair<std::string,bool>>;
        std::optional<Entries> entries;
        bool cache_dir{};
        std::ifstream stream;
        std::optional<uint64_t> stream_pos; // Known read cursor of the buffered host stream.
        uint64_t size{},pos{},flags{};
        std::shared_ptr<Buffer> buffer;
        std::time_t modified{};
    };
    std::array<File,32> slots;
    std::optional<std::string> cache_id;
    bool cache_dirty{},cache_mounted{};
    // Present only for the host-selected durable --cache volume, never a guest path.
    std::function<void(DiscFileTable&)> checkpoint_cache;
    std::map<std::string,std::shared_ptr<Buffer>> files;
    struct Directory { uint32_t mode; std::time_t modified; };
    std::map<std::string, Directory> directories;
    std::string pending_game;
    std::map<std::string,SFOMetadata> game_data;
    static constexpr uint64_t capacity=64ull<<20;
    uint32_t rename_virtual(const std::string& from,const std::string& to);
    uint64_t free_bytes() const {
        uint64_t used=0;
        for(auto& [name,file]:files) used+=file->size();
        return capacity-used;
    }
    void clear_cache() {
        for(auto& f:slots) if(f.cache_dir) f.entries.reset();
        for(auto& f:slots) if(f.buffer && f.buffer->cache) f.buffer.reset();
        auto on_cache=[](const auto& item){return item.first.starts_with("/dev_hdd1/");};
        std::erase_if(files,on_cache);
        std::erase_if(directories,on_cache);
        directories.emplace(cache_root,Directory{0777,std::time(nullptr)});
        cache_dirty=true;
    }
    bool writable_path(std::string_view path) const {
        if(path.starts_with(cache_prefix)) return cache_mounted && cache_path(path);
        constexpr std::string_view prefix="/dev_hdd0/game/";
        if(!path.starts_with(prefix)) {
            constexpr std::string_view root="/dev_hdd0/";
            if(!path.starts_with(root) || path.size()>1024 || !directories.contains("/dev_hdd0")) return false;
            auto relative=path.substr(root.size());
            auto top=relative.substr(0,relative.find('/'));
            return top!="game" && top!="home" && valid_components(relative);
        }
        auto slash=path.find('/',prefix.size());
        return slash!=path.npos && game_data.contains(std::string(path.substr(0,slash)));
    }
};
}
