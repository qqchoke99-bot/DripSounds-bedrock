#include "drip/DripEngine.hpp"

#include <chrono>
#include <cmath>

namespace drip {

namespace {
constexpr std::uint64_t kRecentPlayWindowMs = 2500;

// Custom-sound registry event keys (used only when useVanillaDripSound is off).
std::string eventNameFor(const DripEvent& event) {
    if (event.kind == DripKind::Water) {
        return event.ontoCauldron ? "drip.water_cauldron" : "drip.water";
    }
    return event.ontoCauldron ? "drip.lava_cauldron" : "drip.lava";
}

// Vanilla Bedrock dripstone drip sound events. Bedrock uses its OWN event
// names (verified against the Bedrock sound definitions) — NOT the Java names
// (block.pointed_dripstone.drip_water / minecraft:pointed_dripstone_drip_water,
// which do not exist in Bedrock and would dispatch to nothing):
//   water lands      -> drip.water.pointed_dripstone
//   lava lands       -> drip.lava.pointed_dripstone
//   into a cauldron  -> cauldron_drip.{water,lava}.pointed_dripstone
std::string vanillaEventNameFor(const DripEvent& event) {
    if (event.kind == DripKind::Water) {
        return event.ontoCauldron ? "cauldron_drip.water.pointed_dripstone"
                                  : "drip.water.pointed_dripstone";
    }
    return event.ontoCauldron ? "cauldron_drip.lava.pointed_dripstone"
                              : "drip.lava.pointed_dripstone";
}
} // namespace

std::uint64_t DripEngine::nowMillis() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void DripEngine::configure(const DripConfig& config) {
    config_ = config;
}

bool DripEngine::loadSounds(const std::filesystem::path& resourceRoot) {
    const std::filesystem::path nsDir = resourceRoot / "waterdripsound";
    const bool ok = registry_.loadFromFile(
        nsDir / "sounds.json", nsDir / "sounds", "waterdripsound");
    return ok;
}

void DripEngine::reset() {
    std::lock_guard<std::mutex> lock(recentMutex_);
    recentPlays_.fill(RecentPlay{});
    recentCursor_ = 0;
}

void DripEngine::onFrame(const WorldView& world, const Vec3& playerFeet) {
    if (!config_.isActive()) return;

    std::vector<DripEvent> events = scanner_.scan(world, playerFeet, config_, rng_);
    for (const auto& event : events) {
        playDrip(event);
    }
}

void DripEngine::playDrip(const DripEvent& event) {
    // Mirror MixinFallAndLandParticle's volume math:
    //   vol = clamp(config.volume * volumeMod, 0, 1)
    //   if useDripstoneSounds: vol *= random*0.7 + 0.3   (vanilla randomization)
    float vol = static_cast<float>(clampf(config_.volume, 0.0, 1.0));
    if (config_.useDripstoneSounds) {
        std::uniform_real_distribution<float> dist(0.3f, 1.0f);
        vol *= dist(rng_);
    }
    // Apply the configured sound category as a volume factor.
    vol *= soundCategoryVolumeFactor(config_.soundCategory);

    if (vol <= 0.001f) return;

    // Route through the injected audio backend, 3D-positioned at the dripstone.
    //
    // By default (useVanillaDripSound = false) we play the bundled real
    // DripSounds audio (FSB FMOD Studio Banks) via FMOD — the actual
    // original-mod audio. If that playback fails for any reason (FMOD system
    // not captured yet, file missing, CreateSound rejected the file), we fall
    // back to the game's own Bedrock drip event so a drip is ALWAYS audible.
    // The optional useVanillaDripSound = true path plays the Bedrock vanilla
    // dripstone drip events directly (drip.water.pointed_dripstone /
    // drip.lava.pointed_dripstone), the Bedrock equivalents of the original
    // Java mod's SoundEvents.POINTED_DRIPSTONE_DRIP_WATER/LAVA.
    bool played = false;
    if (audioBackend_) {
        if (config_.useVanillaDripSound) {
            played = audioBackend_->playEventSound(
                vanillaEventNameFor(event), event.position, vol, 1.0f, true);
        } else {
            const SoundVariant* variant = registry_.pickRandom(eventNameFor(event), rng_);
            if (variant && !variant->filePath.empty()) {
                played = audioBackend_->playSound(
                    variant->filePath, event.position, vol, variant->pitch, true);
            }
            if (!played) {
                played = audioBackend_->playEventSound(
                    vanillaEventNameFor(event), event.position, vol, 1.0f, true);
            }
        }
    }

    // Record the playback ONLY after something actually played. GameBridge
    // uses this to suppress the game's matching native drip sound (fired when
    // the droplet lands, in a later tick) so we never double up. Recording
    // before the playback attempt meant every failure mode (FMOD not ready,
    // missing file) also muted the game's own drip sound — total silence.
    if (played) {
        const std::uint64_t now = nowMillis();
        std::lock_guard<std::mutex> lock(recentMutex_);
        recentPlays_[recentCursor_ % recentPlays_.size()] = RecentPlay{event.position, now, true};
        ++recentCursor_;
    }
}

bool DripEngine::hasRecentDripNear(const Vec3& pos) const {
    const std::uint64_t now = nowMillis();
    std::lock_guard<std::mutex> lock(recentMutex_);
    for (const auto& entry : recentPlays_) {
        if (!entry.valid) continue;
        if (now - entry.timeMs > kRecentPlayWindowMs) continue;
        const float dx = pos.x - entry.pos.x;
        const float dy = pos.y - entry.pos.y;
        const float dz = pos.z - entry.pos.z;
        // Vanilla drip sounds are emitted at roughly the dripstone block position.
        if ((dx * dx + dz * dz) <= 16.0f && std::abs(dy) <= 6.0f) {
            return true;
        }
    }
    return false;
}

} // namespace drip
