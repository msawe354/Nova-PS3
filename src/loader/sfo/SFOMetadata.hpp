#pragma once
#include <cstdint>
#include <string>
#include <span>
#include <optional>
namespace nova {
struct SFOMetadata {
    std::string title,id,version; // version is APP_VER, as displayed by GameLoader.
    std::optional<uint32_t> parental_level,resolution,sound_format;
    std::optional<std::string> content_version,system_version; // VERSION and PS3_SYSTEM_VER
};
SFOMetadata parse_sfo(std::span<const std::uint8_t> data);
}
