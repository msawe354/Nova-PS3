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
    if (args.size()>2 && (first=="--elf" || first=="--boot") && path_at(1)) {
        CommandLineOptions opts{first=="--elf"?Mode::Executable:Mode::Boot,args[1]};
        for (std::size_t i=2;i<args.size();i+=2) {
            if (!path_at(i+1)) return std::nullopt;
            const std::filesystem::path flag(args[i]);
            if (flag=="--cache" && opts.cache.empty()) opts.cache=args[i+1];
            else if (flag=="--mount" && opts.mode==Mode::Executable && opts.mount.empty())
                opts.mount=args[i+1];
            else if (flag=="--pad-replay" && opts.mode==Mode::Executable && opts.pad_replay.empty())
                opts.pad_replay=args[i+1];
            else return std::nullopt;
        }
        return opts;
    }
    if (args.size()!=2 || !path_at(1))
        return std::nullopt;
    if (first == "--boot") return CommandLineOptions{Mode::Boot, args[1]};
    if (first == "--disc") return CommandLineOptions{Mode::Inspect, args[1]};
    if (first == "--check") return CommandLineOptions{Mode::Check, args[1]};
    if (first == "--elf") return CommandLineOptions{Mode::Executable, args[1]};
    return std::nullopt;
}
}
