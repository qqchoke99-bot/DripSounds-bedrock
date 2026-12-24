#pragma once

#include "core/Signatures.hpp"
#include "drip/Types.hpp"

#include <pl/memory/Hook.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace drip::core {

class GameBridge {
public:
    using TickCallback = std::function<void(const drip::WorldView& world,
                                            const drip::Vec3& playerFeet)>;
    using ResetCallback = std::function<void()>;

    static GameBridge& get();

    using SuppressionPredicate = std::function<bool(const drip::Vec3& pos)>;

    bool installHooks(const ResolvedSignatures& sigs,
                      TickCallback onTick,
                      ResetCallback onReset,
                      SuppressionPredicate suppressNear);
    void uninstallHooks();

    // Hook dispatchers
    void handleNormalTick(void* actor);
    void handleClientInstanceUpdate(void* clientInstance, bool a2);
    void handleLevelInit(void* level);
    void handleLevelDtor(void* level);
    void captureSoundEngine(void* soundEngine);
    bool shouldSuppressVanillaSound(const std::string& name, const drip::Vec3& pos);

    // Play a sound event (e.g. the vanilla dripstone drip) through the game's
    // SoundEngine::play, the Bedrock equivalent of the Java mod's
    // level.playLocalSound(soundEvent, ...). Calls the original (unhooked)
    // SoundEngine::play directly so our own drip is never intercepted/suppressed.
    // Returns true when the SoundEngine accepted the event (non-zero handle).
    bool dispatchSoundEvent(const std::string& soundEventName,
                            const drip::Vec3& pos,
                            float volume,
                            float pitch);

private:
    GameBridge() = default;

    ResolvedSignatures sigs_{};
    TickCallback onTick_;
    ResetCallback onReset_;
    SuppressionPredicate suppressNear_;

    std::atomic<void*> clientInstance_{nullptr};
    std::atomic<void*> currentLevel_{nullptr};
    std::atomic<void*> soundEngine_{nullptr};
    std::atomic<std::uint64_t> tickCounter_{0};

    pl::memory::HookHandle normalTickHook_;
    pl::memory::HookHandle clientUpdateHook_;
    pl::memory::HookHandle levelInitHook_;
    pl::memory::HookHandle levelDtorHook_;
    pl::memory::HookHandle soundPlayHook_;
    pl::memory::HookHandle soundPlayOptionsHook_;
};

} // namespace drip::core
