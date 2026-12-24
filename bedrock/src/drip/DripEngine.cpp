#include "drip/DripEngine.hpp"

#include <chrono>
#include <cmath>

namespace drip {

namespace {
constexpr std::uint64_t kRecentPlayWindowMs = 2500;

std::string eventNameFor(DripKind kind) {
    return kind == DripKind::Water ? "drip.water" : "drip.lava";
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
    const std::string eventName = eventNameFor(event.kind);
    const SoundVariant* variant = registry_.pickRandom(eventName, rng_);
    if (!variant || variant->filePath.empty()) return;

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

    // Route through the injected audio backend (the FMOD backend on Android),
    // 3D-positioned at the dripstone.
    if (audioBackend_) {
        audioBackend_->playSound(
            variant->filePath, event.position, vol, variant->pitch, true);
    }

    // Record the playback so GameBridge can suppress a matching vanilla drip.
    const std::uint64_t now = nowMillis();
    {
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
