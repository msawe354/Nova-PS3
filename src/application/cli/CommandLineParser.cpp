#include "application/cli/CommandLineOptions.hpp"

namespace nova {
std::optional<CommandLineOptions> parse_command_line(Arguments args) {
    if (args.empty()) {
#ifdef _WIN32
        return CommandLineOptions{Mode::Launcher, {}};
#else
        return CommandLineOptions{Mode::Help, {}};
#endif
    }
    const std::filesystem::path first(args.front());
    if (args.size() == 1) {
        if (first == "--help" || first == "-h")
            return CommandLineOptions{Mode::Help, {}};
        if (!first.empty() && first.native().front() != '-')
            return CommandLineOptions{Mode::Auto, first};
    }
    const auto path_at=[&](std::size_t i) {return i<args.size() && *args[i] && *args[i]!='-';};
    if (args.size()==4 && first=="--elf" && path_at(1) &&
        std::filesystem::path(args[2])=="--pad-replay" && path_at(3))
        return CommandLineOptions{Mode::Executable,args[1],args[3]};
    if (args.size()!=2 || !path_at(1))
        return std::nullopt;
    if (first == "--boot") return CommandLineOptions{Mode::Boot, args[1]};
    if (first == "--disc") return CommandLineOptions{Mode::Inspect, args[1]};
    if (first == "--check") return CommandLineOptions{Mode::Check, args[1]};
    if (first == "--elf") return CommandLineOptions{Mode::Executable, args[1]};
    return std::nullopt;
}
}
