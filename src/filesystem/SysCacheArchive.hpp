#pragma once
#include <filesystem>
#include <memory>

namespace nova {
struct DiscFileTable;

// An opt-in, host-selected file. Guest names are archive keys only; no guest
// path is ever passed to the host filesystem.
class SysCacheArchive {
    struct Backing;
    std::shared_ptr<Backing> backing_;
public:
    explicit SysCacheArchive(const std::filesystem::path& path);
    SysCacheArchive(const SysCacheArchive&)=delete;
    SysCacheArchive& operator=(const SysCacheArchive&)=delete;
    ~SysCacheArchive();
    void load(DiscFileTable& table) const;
    void save(const DiscFileTable& table) const;
};
}
