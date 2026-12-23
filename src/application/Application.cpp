#include "application/Application.hpp"
#include "application/cli/CommandLineOptions.hpp"
#include "application/cli/PadReplay.hpp"
#include "loader/GameLoader.hpp"
#include <ostream>
#include <stdexcept>

namespace nova {
int run(const CommandLineOptions& options, std::ostream& log) {
    const auto& path = options.input;
    const auto status = std::filesystem::status(path);
    if (!std::filesystem::exists(status))
        throw std::runtime_error("Input path does not exist.");

    const bool directory = std::filesystem::is_directory(status);
    const bool detect = options.mode == Mode::Auto || options.mode == Mode::Check;
    const bool disc = detect ? directory : options.mode != Mode::Executable;
    if (disc && !directory)
        throw std::runtime_error("Expected a disc directory containing PS3_GAME.");
    if (!disc && !std::filesystem::is_regular_file(status))
        throw std::runtime_error("Expected an ELF or SELF file.");
    const auto action = options.mode == Mode::Check ? BootAction::CheckImports :
                        options.mode == Mode::Inspect ? BootAction::Inspect : BootAction::Execute;
    auto sampler=options.pad_replay.empty()?PadSampler{}:load_pad_replay(options.pad_replay);
    const int result=boot(path,disc,action,log,std::move(sampler),options.cache,options.mount);
    if(result==4)
        log<<"Cannot load encrypted SELF (exit 4). PPU execution has not started.\n";
    return result;
}
}
