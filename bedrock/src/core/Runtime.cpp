#include "core/Runtime.hpp"
#include "core/Config.hpp"
#include "core/FmodAudio.hpp"
#include "core/GameBridge.hpp"
#include "core/Signatures.hpp"
#include "core/Version.hpp"

#include <filesystem>

namespace drip::core {

Runtime& Runtime::get() {
    static Runtime instance;
    return instance;
}

bool Runtime::load(pl::mod::ModContext& context) {
    if (loaded_) return true;

    auto& logger = context.logger();
    logger.info("Loading {} v{}", Name, Version);

    const std::string modId = context.id().empty() ? std::string(ModId) : context.id();
    ConfigManager::get().initialize(context.configDir(), modId);

    if (!FmodAudioBackend::get().initialize(false)) {
        logger.info("libfmod.so not yet loaded at load time; will hook on enable");
    }

    std::filesystem::path resourceRoot = context.resourceDir();
    if (!std::filesystem::exists(resourceRoot / "waterdripsound") &&
        std::filesystem::exists(context.modRootPath() / "waterdripsound")) {
        resourceRoot = context.modRootPath();
    }

    engine_.configure(ConfigManager::get().config());
    if (!engine_.loadSounds(resourceRoot)) {
        logger.error("Failed to load DripSounds sound resources from {}", resourceRoot.string());
        return false;
    }
    logger.info("Loaded DripSounds sound resources from {}", resourceRoot.string());

    ConfigManager::get().registerMenu();
    loaded_ = true;
    return true;
}

bool Runtime::enable(pl::mod::ModContext& context) {
    if (!loaded_) return false;
    if (enabled_) return true;

    auto& logger = context.logger();
    if (!FmodAudioBackend::get().initialize(true)) {
        logger.warn("libfmod.so hooks could not be installed; drip audio may be silent");
    }

    ResolvedSignatures sigs;
    if (!sigs.resolveAll()) {
        logger.error("Failed to resolve required Minecraft Bedrock signatures");
        return false;
    }

    // Keep the engine config in sync with the (possibly edited) config file.
    engine_.configure(ConfigManager::get().config());
    engine_.setAudioBackend(&FmodAudioBackend::get());

    bool ok = GameBridge::get().installHooks(
        sigs,
        [this](const drip::WorldView& world, const drip::Vec3& playerFeet) {
            std::lock_guard<std::mutex> lock(engineMutex_);
            engine_.onFrame(world, playerFeet);
        },
        [this]() {
            std::lock_guard<std::mutex> lock(engineMutex_);
            engine_.reset();
        },
        [this](const drip::Vec3& pos) {
            std::lock_guard<std::mutex> lock(engineMutex_);
            return engine_.hasRecentDripNear(pos);
        });

    if (!ok) {
        logger.error("Failed to install NormalTick hook");
        return false;
    }

    logger.info("{} enabled (abi={}, sound hooks: play={}, playOptions={})",
                Name,
                abiName(sigs.abi),
                sigs.soundEnginePlay != 0 ? "active" : "unavailable",
                sigs.soundEnginePlayOptions != 0 ? "active" : "unavailable");
    enabled_ = true;
    return true;
}

bool Runtime::disable(pl::mod::ModContext&) {
    if (!enabled_) return true;
    GameBridge::get().uninstallHooks();
    {
        std::lock_guard<std::mutex> lock(engineMutex_);
        engine_.reset();
    }
    enabled_ = false;
    return true;
}

bool Runtime::unload(pl::mod::ModContext& context) {
    disable(context);
    ConfigManager::get().unregisterMenu();
    FmodAudioBackend::get().shutdown();
    loaded_ = false;
    return true;
}

} // namespace drip::core
