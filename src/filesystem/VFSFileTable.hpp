#pragma once
#include "loader/sfo/SFOMetadata.hpp"
#include <array>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace nova {
struct DiscFileTable {
    struct Buffer : std::vector<uint8_t> {
        bool cache{};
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
    std::map<std::string,std::shared_ptr<Buffer>> files;
    struct Directory { uint32_t mode; std::time_t modified; };
    std::map<std::string, Directory> directories;
    std::string pending_game;
    std::map<std::string,SFOMetadata> game_data;
    static constexpr uint64_t capacity=64ull<<20;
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
        directories.emplace("/dev_hdd1/cache",Directory{0777,std::time(nullptr)});
    }
    bool writable_path(std::string_view path) const {
        if(path.starts_with("/dev_hdd1/cache/")) return cache_id.has_value();
        constexpr std::string_view prefix="/dev_hdd0/game/";
        if(!path.starts_with(prefix)) return false;
        auto slash=path.find('/',prefix.size());
        return slash!=path.npos && game_data.contains(std::string(path.substr(0,slash)));
    }
};
}
