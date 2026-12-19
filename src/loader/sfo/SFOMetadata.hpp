#pragma once
#include <cstdint>
#include <string>
#include <span>
namespace nova {
struct SFOMetadata { std::string title,id,version; };
SFOMetadata parse_sfo(std::span<const std::uint8_t> data);
}
