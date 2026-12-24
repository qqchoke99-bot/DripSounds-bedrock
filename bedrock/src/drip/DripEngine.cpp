#include "drip/DripEngine.hpp"

#include <chrono>
#include <cmath>

namespace drip {

namespace {
constexpr std::uint64_t kRecentPlayWindowMs = 2500;

// Custom-sound registry event keys (used only when useVanillaDripSound is off).
std::string eventNameFor(DripKind kind) {
    return kind == DripKind::Water ? "drip.water" : "drip.lava";
}

// Vanilla Bedrock dripstone drip sound events — the exact sounds the original
// Java DripSounds mod plays (SoundEvents.POINTED_DRIPSTONE_DRIP_WATER/LAVA).
std::string vanillaEventNameFor(DripKind kind) {
    return kind == DripKind::Water
               ? "minecraft:pointed_dripstone_drip_water"
               : "minecraft:pointed_dripstone_drip_lava";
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

    // Record the playback first so GameBridge can suppress the game's matching
    // native drip sound (fired later in the same tick), preventing double audio.
    const std::uint64_t now = nowMillis();
    {
        std::lock_guard<std::mutex> lock(recentMutex_);
        recentPlays_[recentCursor_ % recentPlays_.size()] = RecentPlay{event.position, now, true};
        ++recentCursor_;
    }

    // Route through the injected audio backend, 3D-positioned at the dripstone.
    //
    // By default (useVanillaDripSound = false) we play the bundled real
    // DripSounds audio (FSB FMOD Studio Banks) via FMOD - the actual
    // original-mod audio, the truest match to the original drop sound. The
    // optional useVanillaDripSound = true path plays the vanilla dripstone drip
    // sound events instead (minecraft:pointed_dripstone_drip_water/_lava),
    // matching the original Java mod's SoundEvents.POINTED_DRIPSTONE_DRIP_*.
    if (audioBackend_) {
        if (config_.useVanillaDripSound) {
            audioBackend_->playEventSound(
                vanillaEventNameFor(event.kind), event.position, vol, 1.0f, true);
        } else {
            const SoundVariant* variant = registry_.pickRandom(eventNameFor(event.kind), rng_);
            if (variant && !variant->filePath.empty()) {
                audioBackend_->playSound(
                    variant->filePath, event.position, vol, variant->pitch, true);
            }
        }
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
