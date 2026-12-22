#pragma once
#include <filesystem>

namespace nova {
// The caller has closed a completed staging file on the destination filesystem.
void durable_replace(const std::filesystem::path& staged,const std::filesystem::path& destination);
}
