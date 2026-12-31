#include "diagnostics/Missing.hpp"
#include "application/Application.hpp"
#include "application/cli/CommandLineOptions.hpp"
#include <iostream>
#include <span>
#include <stdexcept>

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    const auto arguments = std::span(argv, static_cast<size_t>(argc)).subspan(1);
    auto options = nova::parse_command_line(arguments);
    if (!options) {
        std::cerr << "Invalid arguments.\n" << nova::usage;
        return 2;
    }
    if (options->mode == nova::Mode::Help) {
        std::cout << nova::usage;
        return 0;
    }

    // Resolve relative game paths before selecting the runtime directory.
    if (!options->input.empty())
        options->input = std::filesystem::absolute(options->input);
    if (!options->pad_replay.empty())
        options->pad_replay = std::filesystem::absolute(options->pad_replay);
    if (!options->mount.empty())
        options->mount = std::filesystem::absolute(options->mount);
    if (!options->cache.empty())
        options->cache = std::filesystem::absolute(options->cache);
#ifdef _WIN32
    const auto home = nova::installation_directory();
    if (options->mode == nova::Mode::Launcher)
        return nova::launch_library(home);
    std::filesystem::current_path(home);
#endif
    if(nova::explore_missing()) nova::missing_calls();
    return nova::run(*options, std::cout);
} catch (const std::exception& error) {
    std::cerr << "NOVA PS3: " << error.what() << '\n';
    return 1;
}
