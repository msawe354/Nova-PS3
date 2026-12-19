#include "application/Application.hpp"
#include "application/cli/CommandLineOptions.hpp"
#include "loader/GameLoader.hpp"
#include <stdexcept>

namespace nova {
int run(const CommandLineOptions& options, std::ostream& log) {
    const auto& path = options.input;
    const auto status = std::filesystem::status(path);
    if (!std::filesystem::exists(status))
        throw std::runtime_error("Input path does not exist.");

    const bool directory = std::filesystem::is_directory(status);
    const bool disc = options.mode == Mode::Auto ? directory : options.mode != Mode::Executable;
    if (disc && !directory)
        throw std::runtime_error("Expected a disc directory containing PS3_GAME.");
    if (!disc && !std::filesystem::is_regular_file(status))
        throw std::runtime_error("Expected an ELF or SELF file.");
    return boot(path, disc, options.mode == Mode::Inspect, log);
}
}
