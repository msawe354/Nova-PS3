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
    if(args.size()==4 && (first=="--boot" || first=="--elf") &&
       std::filesystem::path(args[2])=="--cache" && *args[1] && *args[1]!='-' &&
       *args[3] && *args[3]!='-')
        return CommandLineOptions{first=="--boot"?Mode::Boot:Mode::Executable,args[1],args[3]};
    if (args.size() != 2 || !*args[1] || *args[1] == '-')
        return std::nullopt;
    if (first == "--boot") return CommandLineOptions{Mode::Boot, args[1]};
    if (first == "--disc") return CommandLineOptions{Mode::Inspect, args[1]};
    if (first == "--check") return CommandLineOptions{Mode::Check, args[1]};
    if (first == "--elf") return CommandLineOptions{Mode::Executable, args[1]};
    return std::nullopt;
}
}
