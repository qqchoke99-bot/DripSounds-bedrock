#pragma once

#include <string>

namespace drip {

// Mirrors DripSoundsConfig.General from the Java mod.
struct DripConfig {
    bool enabled = true;

    // 0.0 .. 1.0 (Java default 0.3). Stored as a float to match the Java
    // config file exactly; the Mod Menu exposes it as a percentage.
    double volume = 0.3;

    // "One in N" chance per dripstone-with-fluid per tick (Java default 10).
    int dripChance = 10;

    // When true, scale volume by rand*0.7+0.3, matching vanilla dripstone
    // drip randomization (Java default true).
    bool useDripstoneSounds = true;

    // When true (default), play the vanilla dripstone drip sound events
    // (minecraft:pointed_dripstone_drip_water / _lava), exactly like the
    // original Java mod — matching its drop sound. When false, play custom
    // sound files from assets/waterdripsound/sounds.json instead.
    bool useVanillaDripSound = true;

    // Sound category string (Java default "ambient"). One of:
    // master, music, records, blocks, players, voices, ambient.
    std::string soundCategory = "ambient";

    // Multipliers applied to the dripstone particle scan range / count,
    // mirroring the Java MixinClientLevel / MixinLevelRenderer mixins.
    double blockAnimateRangeMultiplier = 1.0;
    double blockAnimateCountMultiplier = 1.0;

    bool isActive() const { return enabled && volume > 0.0; }
};

} // namespace drip
