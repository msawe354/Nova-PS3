#pragma once
#include <filesystem>
#include <iosfwd>
namespace nova {
enum class BootAction { Execute, Inspect, CheckImports };
int boot(const std::filesystem::path& path,bool disc,BootAction action,std::ostream& log,
         const std::filesystem::path& cache_file={});
}
