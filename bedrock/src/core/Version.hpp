#pragma once

#include <string_view>

namespace drip::core {

inline constexpr std::string_view Name = "Drip Sounds";
inline constexpr std::string_view ModId = "waterdripsound";
inline constexpr std::string_view Author = "pieking1215 (Bedrock Port by qqchoke99-bot)";
inline constexpr std::string_view Description =
    "Plays configurable water and lava dripstone drip sounds on Minecraft Bedrock, "
    "with adjustable drip chance, volume, sound category, and dripstone particle "
    "scan range/count. A native Bedrock port of the DripSounds Java mod.";
inline constexpr std::string_view Version = "1.0.0";

} // namespace drip::core
