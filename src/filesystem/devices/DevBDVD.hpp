#pragma once
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string_view>

namespace nova {
class Bdvd {
    std::filesystem::path root;
public:
    explicit Bdvd(std::filesystem::path base):root(std::filesystem::canonical(base)) {
        if(root.filename()=="PS3_GAME") root=root.parent_path();
        if(!std::filesystem::is_regular_file(root/"PS3_GAME"/"PARAM.SFO"))
            throw std::runtime_error("not a PS3 game directory");
    }

    std::filesystem::path resolve(std::string_view name, bool allow_directory=false) const {
        if(allow_directory && (name=="/dev_bdvd" || name=="/dev_bdvd/")) return root;
        constexpr std::string_view prefix="/dev_bdvd/";
        if(!name.starts_with(prefix)) throw std::invalid_argument("unmounted path");
        name.remove_prefix(prefix.size());
        if(name.empty() || name.find_first_of("\\:")!=name.npos || name.find('\0')!=name.npos)
            throw std::invalid_argument("invalid disc filename");
        std::filesystem::path path=root;
        for(const auto& part:std::filesystem::path(name)) {
            if(part.empty() || part.has_root_path() || part==".." || part==".")
                throw std::invalid_argument("invalid disc component");
            path/=part;
        }
        path=std::filesystem::canonical(path);
        auto rel=path.lexically_relative(root);
        if(rel.empty() || *rel.begin()==".." || (!std::filesystem::is_regular_file(path) &&
           !(allow_directory && std::filesystem::is_directory(path))))
            throw std::invalid_argument("outside disc");
        return path;
    }
    void read(std::string_view name, std::uint64_t offset, std::span<unsigned char> out) const {
        std::ifstream file(resolve(name),std::ios::binary|std::ios::ate);
        auto size=file.tellg();
        if(size<0 || offset>std::uint64_t(size) || out.size()>std::uint64_t(size)-offset)
            throw std::out_of_range("disc read exceeds file");
        if(!file.seekg(offset).read(reinterpret_cast<char*>(out.data()),out.size()))
            throw std::runtime_error("disc read failed");
    }
};
}
