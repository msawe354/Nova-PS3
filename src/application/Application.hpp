#pragma once
#include <filesystem>
#include <iosfwd>

namespace nova {
struct CommandLineOptions;
int run(const CommandLineOptions& options, std::ostream& log);
#ifdef _WIN32
std::filesystem::path installation_directory();
int launch_library(const std::filesystem::path& home);
#endif
}
