#pragma once
#include <filesystem>

namespace nova {
struct DiscFileTable;

// An opt-in, host-selected file. Guest names are archive keys only; no guest
// path is ever passed to the host filesystem.
class SysCacheArchive {
    std::filesystem::path path_, lock_, staging_;
    bool synced_{};
    void write_snapshot(const DiscFileTable& table,bool durable) const;
public:
    explicit SysCacheArchive(const std::filesystem::path& path);
    SysCacheArchive(const SysCacheArchive&)=delete;
    SysCacheArchive& operator=(const SysCacheArchive&)=delete;
    ~SysCacheArchive();
    void load(DiscFileTable& table) const;
    void save(const DiscFileTable& table);
    void checkpoint(DiscFileTable& table);
};
}
