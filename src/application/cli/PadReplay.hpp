#pragma once
#include "hle/input/PadInput.hpp"
#include <filesystem>

namespace nova {
PadSampler load_pad_replay(const std::filesystem::path&);
}
