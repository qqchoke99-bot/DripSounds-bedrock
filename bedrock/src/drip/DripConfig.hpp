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

    // When true, play the vanilla dripstone drip sound events
    // (minecraft:pointed_dripstone_drip_water / _lava), matching the original
    // Java mod's SoundEvents.POINTED_DRIPSTONE_DRIP_WATER/LAVA. When false
    // (default), play the bundled real DripSounds audio (FSB FMOD Studio Banks
    // from assets/waterdripsound/sounds) via FMOD — the actual original-mod
    // audio, which is the truest match to the original mod's drop sound.
    bool useVanillaDripSound = false;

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
