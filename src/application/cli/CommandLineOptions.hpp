#pragma once
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

namespace nova {
enum class Mode { Launcher, Help, Auto, Boot, Inspect, Executable, Check };
struct CommandLineOptions {
    Mode mode;
    std::filesystem::path input;
    std::filesystem::path pad_replay{};
    std::filesystem::path cache{};
    std::filesystem::path mount{};
};
inline constexpr std::string_view usage =
    "NOVA PS3\n"
#ifdef _WIN32
    "  nova               Open the game library\n"
#endif
    "  nova PATH          Boot a disc directory or run an ELF/SELF file\n"
    "  nova --boot DIR    Boot a directory containing PS3_GAME\n"
    "  nova --disc DIR    Inspect a disc without running it\n"
    "  nova --check PATH  Check static imports of a disc, ELF or SELF without execution\n"
    "  nova --elf FILE    Run an ELF/SELF file\n"
    "  nova --elf FILE --mount DIR    Mount disc data at /dev_bdvd and use its PARAM.SFO\n"
    "  nova --elf FILE --pad-replay FILE    Replay port-0 digital samples for offline testing\n"
    "  Append --cache FILE to --boot DIR or --elf FILE to persist guest system cache.\n"
    "  nova --help        Show this help\n";

using Arguments = std::span<std::filesystem::path::value_type* const>;
std::optional<CommandLineOptions> parse_command_line(Arguments args);
}
