#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace drip {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }

    float lengthSq() const { return x * x + y * y + z * z; }
    float length() const { return std::sqrt(lengthSq()); }
    float horizontalLengthSq() const { return x * x + z * z; }
};

struct BlockPos {
    int x = 0;
    int y = 0;
    int z = 0;

    constexpr BlockPos() = default;
    constexpr BlockPos(int x_, int y_, int z_) : x(x_), y(y_), z(z_) {}

    static BlockPos containing(double x, double y, double z) {
        return {
            static_cast<int>(std::floor(x)),
            static_cast<int>(std::floor(y)),
            static_cast<int>(std::floor(z))
        };
    }

    constexpr BlockPos above(int n = 1) const { return {x, y + n, z}; }
    constexpr BlockPos below(int n = 1) const { return {x, y - n, z}; }

    constexpr bool operator==(const BlockPos& o) const = default;
};

struct BlockSnapshot {
    std::string id; // e.g. "minecraft:dripstone_block"
    bool isAir = true;
    bool isLiquid = false;
    bool isWater = false;
    bool isLava = false;
    bool isSolidBlocking = false;
    bool isWaterlogged = false;
    std::unordered_map<std::string, std::string> properties;
};

class WorldView {
public:
    virtual ~WorldView() = default;
    virtual BlockSnapshot getBlock(const BlockPos& pos) const = 0;
    virtual std::uint64_t getGameTick() const = 0;
};

class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;

    // Play an audio file (e.g. a custom .fsb/.ogg/.wav). Returns true when the
    // backend actually started playback — callers use this to decide whether to
    // fall back to the vanilla event and whether to suppress the game's own
    // drip sound (suppression must NEVER happen for a playback that failed, or
    // the player hears nothing at all).
    virtual bool playSound(const std::string& filePath,
                           const Vec3& pos,
                           float volume,
                           float pitch,
                           bool isMono) = 0;

    // Play a sound event by name through the game's sound system (the Bedrock
    // equivalent of the Java mod's level.playLocalSound(soundEvent, ...)).
    // Returns true when the event was dispatched to a live SoundEngine.
    virtual bool playEventSound(const std::string& soundEventName,
                                const Vec3& pos,
                                float volume,
                                float pitch,
                                bool isMono) = 0;
};

inline float clampf(float v, float lo, float hi) { return std::clamp(v, lo, hi); }

// DripSounds Java mod SoundSource categories mapped to a simple volume factor.
// In Bedrock the sound category mostly routes/attenuates audio; since DripSounds
// plays through FMOD directly we apply a per-category volume multiplier so the
// configured category behaves sensibly.
inline float soundCategoryVolumeFactor(std::string_view category) {
    if (category == "master") return 1.0f;
    if (category == "music") return 0.6f;
    if (category == "records") return 0.6f;
    if (category == "blocks") return 0.8f;
    if (category == "players") return 0.8f;
    if (category == "voices") return 0.6f;
    // "ambient" (the DripSounds default) and anything unknown: full volume.
    return 1.0f;
}

} // namespace drip
