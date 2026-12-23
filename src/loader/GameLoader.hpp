#pragma once
#include "hle/input/PadInput.hpp"
#include <filesystem>
#include <iosfwd>
namespace nova {
enum class BootAction { Execute, Inspect, CheckImports };
int boot(const std::filesystem::path& path,bool disc,BootAction action,std::ostream& log,PadSampler input={},
         const std::filesystem::path& cache_file={},const std::filesystem::path& data_root={});
}
