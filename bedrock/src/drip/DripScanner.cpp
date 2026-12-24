#include "drip/DripScanner.hpp"

#include <algorithm>
#include <cmath>

namespace drip {

bool DripScanner::isDripstone(const BlockSnapshot& block) {
    // Bedrock pointed-dripstone block id. Match both the canonical id and any
    // id containing "dripstone" so variant/namespaced states are covered.
    if (block.id == "minecraft:dripstone_block") return true;
    if (block.id.find("dripstone") != std::string::npos) return true;
    return false;
}

namespace {
// A drip landing in a cauldron plays the cauldron drip variant (both in the
// bundled sounds.json and in the vanilla Bedrock sound definitions).
bool isCauldron(const std::string& id) {
    return id == "minecraft:cauldron" || id.ends_with("_cauldron");
}
} // namespace

std::vector<DripEvent> DripScanner::scan(const WorldView& world,
                                         const Vec3& playerFeet,
                                         const DripConfig& config,
                                         std::mt19937& rng) const {
    std::vector<DripEvent> events;
    if (!config.isActive()) return events;

    // Scale the scan radius and iteration budget by the configured multipliers,
    // mirroring MixinClientLevel (range) and MixinClientLevel/MixinLevelRenderer
    // (count) from the Java mod.
    const float rangeF = static_cast<float>(kBaseAnimateRange * config.blockAnimateRangeMultiplier);
    int range = static_cast<int>(std::round(rangeF));
    range = std::clamp(range, 1, kMaxRange);

    const int budget = static_cast<int>(std::round(
        static_cast<double>(kBaseAnimateCount) * config.blockAnimateCountMultiplier));
    const int samples = std::clamp(budget, 0, kMaxSampleBudget);
    if (samples <= 0) return events;

    // Probability a given dripstone-with-fluid triggers a drip this tick.
    // Java: doAnimateTick has a 1-in-10 chance (the constant DripSounds replaces
    // with dripChance). We use 1/dripChance to match "one in N".
    const double chance = config.dripChance > 0
                              ? 1.0 / static_cast<double>(config.dripChance)
                              : 1.0;

    const BlockPos feetPos = BlockPos::containing(playerFeet.x, playerFeet.y, playerFeet.z);

    std::uniform_int_distribution<int> dxDist(-range, range);
    std::uniform_int_distribution<int> dzDist(-range, range);
    std::uniform_int_distribution<int> dyDist(-range, range);
    std::uniform_real_distribution<double> rollDist(0.0, 1.0);

    for (int i = 0; i < samples; ++i) {
        const int bx = feetPos.x + dxDist(rng);
        const int by = feetPos.y + dyDist(rng);
        const int bz = feetPos.z + dzDist(rng);

        BlockSnapshot block = world.getBlock(BlockPos{bx, by, bz});
        if (!isDripstone(block)) continue;

        // A drip needs a fluid source directly above the dripstone.
        BlockSnapshot above = world.getBlock(BlockPos{bx, by + 1, bz});
        if (above.isWater) {
            if (rollDist(rng) < chance) {
                BlockSnapshot below = world.getBlock(BlockPos{bx, by - 1, bz});
                events.push_back({DripKind::Water,
                                  {static_cast<float>(bx) + 0.5f,
                                   static_cast<float>(by) + 0.5f,
                                   static_cast<float>(bz) + 0.5f},
                                  isCauldron(below.id)});
            }
        } else if (above.isLava) {
            // Lava drips only sound when landing on a block or non-lava fluid,
            // matching MixinFallAndLandParticle's lava condition.
            BlockSnapshot below = world.getBlock(BlockPos{bx, by - 1, bz});
            if (!below.isLava && rollDist(rng) < chance) {
                events.push_back({DripKind::Lava,
                                  {static_cast<float>(bx) + 0.5f,
                                   static_cast<float>(by) + 0.5f,
                                   static_cast<float>(bz) + 0.5f},
                                  isCauldron(below.id)});
            }
        }
    }
    return events;
}

} // namespace drip
