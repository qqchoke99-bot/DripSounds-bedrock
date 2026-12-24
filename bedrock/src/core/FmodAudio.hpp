#pragma once

#include "drip/Types.hpp"

#include <pl/memory/Hook.hpp>

#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>

namespace drip::core {

// Plays drip sounds through the game's bundled libfmod.so. Hooks FMOD_System_Create
// / FMOD::System::init / FMOD::System::update to capture the FMOD system, then
// plays cached, 3D-positioned sounds for drip events.
class FmodAudioBackend final : public drip::IAudioBackend {
public:
    static FmodAudioBackend& get();

    bool initialize(bool allowLoad = true);
    void shutdown();

    bool playSound(const std::string& filePath,
                   const drip::Vec3& pos,
                   float volume,
                   float pitch,
                   bool isMono) override;

    // Event-based playback is handled by SoundEngineBackend (which routes
    // through the game's SoundEngine). FMOD only plays files, so this always
    // reports failure here (the caller then falls back appropriately).
    bool playEventSound(const std::string& /*soundEventName*/,
                        const drip::Vec3& /*pos*/,
                        float /*volume*/,
                        float /*pitch*/,
                        bool /*isMono*/) override {
        return false;
    }

    bool playSoundWithResult(const std::string& filePath,
                             const drip::Vec3& pos,
                             float volume,
                             float pitch,
                             bool isMono);

    bool hasSystem() const { return fmodSystem_.load(std::memory_order_acquire) != nullptr; }

    // Called from FMOD hooks
    void onFmodSystemReady(void* system);

private:
    FmodAudioBackend() = default;
    ~FmodAudioBackend() override = default;

    void* getOrCreateSound(void* sys, const std::string& filePath, bool is3D);
    void clearSoundCache();

    std::atomic<void*> fmodSystem_{nullptr};
    void* fmodHandle_ = nullptr;

    pl::memory::HookHandle createHook_;
    pl::memory::HookHandle initHook_;
    pl::memory::HookHandle updateHook_;

    std::mutex mutex_;
    std::unordered_map<std::string, void*> soundCache_;
};

} // namespace drip::core
