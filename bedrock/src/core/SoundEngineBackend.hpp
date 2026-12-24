#pragma once

#include "core/FmodAudio.hpp"
#include "core/GameBridge.hpp"
#include "drip/Types.hpp"

namespace drip::core {

// Combined audio backend injected into the DripEngine:
//  - playEventSound() dispatches a sound event through the game's
//    SoundEngine::play (the vanilla dripstone drip path, matching the original
//    Java mod).
//  - playSound() falls back to the FMOD backend for custom sound files
//    (used only when useVanillaDripSound is disabled).
class SoundEngineBackend final : public drip::IAudioBackend {
public:
    void playSound(const std::string& filePath,
                   const drip::Vec3& pos,
                   float volume,
                   float pitch,
                   bool isMono) override {
        FmodAudioBackend::get().playSound(filePath, pos, volume, pitch, isMono);
    }

    void playEventSound(const std::string& soundEventName,
                        const drip::Vec3& pos,
                        float volume,
                        float pitch,
                        bool /*isMono*/) override {
        GameBridge::get().dispatchSoundEvent(soundEventName, pos, volume, pitch);
    }
};

} // namespace drip::core
