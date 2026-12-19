#pragma once
#include <filesystem>
#include <iosfwd>
namespace nova {
int boot(const std::filesystem::path& path,bool disc,bool inspect,std::ostream& log);
}
