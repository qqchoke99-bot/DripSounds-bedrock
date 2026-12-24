#pragma once

#include "drip/DripConfig.hpp"
#include "drip/DripScanner.hpp"
#include "drip/SoundRegistry.hpp"
#include "drip/Types.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <random>
#include <string>

namespace drip {

// Drives the DripSounds behavior each game tick: scan for drip events and play
// the matching water/lava drip sound via the audio backend. Also tracks recent
// playbacks so the GameBridge can suppress vanilla drip sounds to avoid doubles.
class DripEngine {
public:
    DripEngine() = default;

    // Inject the audio backend (the FMOD backend on Android). When null, drip
    // events are detected but no sound is played — keeping the engine testable
    // on the host without FMOD/preloader dependencies.
    void setAudioBackend(IAudioBackend* backend) { audioBackend_ = backend; }

    void configure(const DripConfig& config);
    const DripConfig& config() const { return config_; }

    bool loadSounds(const std::filesystem::path& resourceRoot);
    void reset();

    // Number of sound events resolved from sounds.json (diagnostics: a zero
    // count means the bundled assets were not found at the resource path).
    std::size_t soundEventCount() const { return registry_.eventCount(); }

    // Called once per tick from the local player's NormalTick.
    void onFrame(const WorldView& world, const Vec3& playerFeet);

    // Whether a DripSounds drip was played near `pos` recently (used by
    // GameBridge to mute a matching vanilla drip sound).
    bool hasRecentDripNear(const Vec3& pos) const;

private:
    struct RecentPlay {
        Vec3 pos{};
        std::uint64_t timeMs = 0;
        bool valid = false;
    };

    void playDrip(const DripEvent& event);
    static std::uint64_t nowMillis();

    DripConfig config_;
    DripScanner scanner_;
    SoundRegistry registry_;
    IAudioBackend* audioBackend_ = nullptr;
    std::mt19937 rng_{0x9E3779B9u};

    mutable std::mutex recentMutex_;
    std::array<RecentPlay, 32> recentPlays_{};
    std::size_t recentCursor_ = 0;
};

} // namespace drip
