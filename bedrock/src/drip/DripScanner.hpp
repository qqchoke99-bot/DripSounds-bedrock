#pragma once

#include "drip/DripConfig.hpp"
#include "drip/Types.hpp"

#include <cstdint>
#include <random>
#include <vector>

namespace drip {

enum class DripKind {
    Water,
    Lava,
};

struct DripEvent {
    DripKind kind;
    Vec3 position; // block-center position of the dripstone the droplet lands on
    bool ontoCauldron = false; // drip lands in/on a cauldron (plays the cauldron variant)
};

// Scans the world around the local player for dripstone blocks that have a
// water/lava source above them, mirroring the Java mod's animateTick random
// sampling (Java iterates 667 positions per tick; DripSounds scales that by
// blockAnimateCountMultiplier and the scan radius by blockAnimateRangeMultiplier).
class DripScanner {
public:
    // Java animateTick iteration budget (the constant DripSounds multiplies).
    static constexpr int kBaseAnimateCount = 667;
    // Java primary scan radius (the constant DripSounds multiplies).
    static constexpr int kBaseAnimateRange = 16;

    // Hard caps to keep per-tick cost bounded on Bedrock's threaded tick.
    static constexpr int kMaxSampleBudget = 1500;
    static constexpr int kMaxRange = 64;

    std::vector<DripEvent> scan(const WorldView& world,
                                const Vec3& playerFeet,
                                const DripConfig& config,
                                std::mt19937& rng) const;

    static bool isDripstone(const BlockSnapshot& block);
};

} // namespace drip
