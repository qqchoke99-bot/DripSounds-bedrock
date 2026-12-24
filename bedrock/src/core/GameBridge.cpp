#include "core/GameBridge.hpp"
#include "core/BedrockAbi.hpp"

#include <pl/Logger.hpp>

#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace drip::core {

namespace {

// Active runtime offset table selected by ResolvedSignatures::abi.
const BedrockOffsets* gOffsets = &offsetsForAbi(BedrockAbi::Unknown);

inline const BedrockOffsets& off() {
    return *gOffsets;
}

// Verified 1.26.62.1 EnTT component FNV-1a 32-bit hashes (only the ones we use).
namespace Hash {
constexpr std::uint32_t ActorUniqueIDComponent = 0x18f957af;
constexpr std::uint32_t ActorDefinitionIdentifierComponent = 0xdeb6534f;
constexpr std::uint32_t ActorDataFlagComponent = 0xc67426f3;
constexpr std::uint32_t FallDistanceComponent = 0xce6b34f6;
} // namespace Hash

struct RawBlockPos {
    int x;
    int y;
    int z;
};

using FnNormalTick = void (*)(void* actor);
using FnClientInstanceUpdate = bool (*)(void* ci, bool a2, bool a3);
using FnLevelInit = bool (*)(void* level, const void* levelName, void* levelSettings,
                             void* experiments, const void* levelId,
                             void* biomeOptLo, void* biomeOptHi);
using FnLevelDtor = void* (*)(void* level);
struct PlaySoundOptionsRaw {
    std::string mName;
    drip::Vec3 mPosition;
};
using FnSoundEnginePlay = std::uint64_t (*)(void* self, const std::string& name,
                                            const drip::Vec3& pos, float volume, float pitch,
                                            void* a4, void* a5);
using FnSoundEnginePlayOptions = std::uint64_t (*)(void* self, const PlaySoundOptionsRaw* options);
using FnClientGetLocalPlayer = void* (*)(void* ci);
using FnBlockSourceGetBlock = const void* (*)(void* bs, const RawBlockPos& pos);

FnNormalTick gOrigNormalTick = nullptr;
FnClientInstanceUpdate gOrigClientUpdate = nullptr;
FnLevelInit gOrigLevelInit = nullptr;
FnLevelDtor gOrigLevelDtor = nullptr;
FnSoundEnginePlay gOrigSoundPlay = nullptr;
FnSoundEnginePlayOptions gOrigSoundPlayOptions = nullptr;

FnClientGetLocalPlayer gGetLocalPlayer = nullptr;
FnBlockSourceGetBlock gBlockSourceGetBlock = nullptr;

void hookNormalTick(void* actor) {
    if (gOrigNormalTick) gOrigNormalTick(actor);
    GameBridge::get().handleNormalTick(actor);
}

bool hookClientInstanceUpdate(void* ci, bool a2, bool a3) {
    GameBridge::get().handleClientInstanceUpdate(ci, a2);
    return gOrigClientUpdate ? gOrigClientUpdate(ci, a2, a3) : false;
}

bool hookLevelInit(void* level, const void* levelName, void* levelSettings,
                   void* experiments, const void* levelId,
                   void* biomeOptLo, void* biomeOptHi) {
    const bool ok = gOrigLevelInit
                        ? gOrigLevelInit(level, levelName, levelSettings, experiments,
                                         levelId, biomeOptLo, biomeOptHi)
                        : false;
    if (ok) {
        GameBridge::get().handleLevelInit(level);
    }
    return ok;
}

void* hookLevelDtor(void* level) {
    GameBridge::get().handleLevelDtor(level);
    return gOrigLevelDtor ? gOrigLevelDtor(level) : level;
}

std::uint64_t hookSoundEnginePlay(void* self, const std::string& name, const drip::Vec3& pos,
                                  float volume, float pitch, void* a4, void* a5) {
    auto& bridge = GameBridge::get();
    bridge.captureSoundEngine(self);

    if (bridge.shouldSuppressVanillaSound(name, pos)) {
        return 0ULL;
    }
    return gOrigSoundPlay ? gOrigSoundPlay(self, name, pos, volume, pitch, a4, a5)
                          : 0ULL;
}

std::uint64_t hookSoundEnginePlayOptions(void* self, const PlaySoundOptionsRaw* options) {
    auto& bridge = GameBridge::get();
    bridge.captureSoundEngine(self);

    if (options) {
        if (bridge.shouldSuppressVanillaSound(options->mName, options->mPosition)) {
            return 0ULL;
        }
    }
    return gOrigSoundPlayOptions ? gOrigSoundPlayOptions(self, options) : 0ULL;
}

template <typename T>
T readMem(const void* base, std::size_t offset) {
    T val{};
    std::memcpy(&val, reinterpret_cast<const std::byte*>(base) + offset, sizeof(T));
    return val;
}

// EnTT 3.16.0 registry storage lookup verified against 1.26.62.1.
const void* enttFindStorage(const void* entityContext, std::uint32_t typeHash) {
    if (!entityContext) return nullptr;
    const void* registry = readMem<const void*>(entityContext, 0x8);
    if (!registry) return nullptr;

    const auto bucketBegin = readMem<std::uintptr_t>(registry, 0x38);
    const auto bucketEnd = readMem<std::uintptr_t>(registry, 0x40);
    if (!bucketBegin || bucketEnd <= bucketBegin) return nullptr;

    const std::size_t bucketCount = (bucketEnd - bucketBegin) / sizeof(std::size_t);
    if (bucketCount == 0 || (bucketCount & (bucketCount - 1)) != 0) return nullptr;

    const std::size_t bucketIdx = static_cast<std::size_t>(typeHash) & (bucketCount - 1);
    std::size_t nodeIdx = *reinterpret_cast<const std::size_t*>(bucketBegin + bucketIdx * sizeof(std::size_t));

    const auto nodesBase = readMem<std::uintptr_t>(registry, 0x50);
    const auto nodesEnd = readMem<std::uintptr_t>(registry, 0x58);
    if (!nodesBase) return nullptr;

    int safety = 0;
    while (nodeIdx != static_cast<std::size_t>(-1) && safety++ < 64) {
        const std::uintptr_t nodePtr = nodesBase + (nodeIdx << 5); // 32 bytes per dense_map node
        if (nodePtr == nodesEnd) break;
        const auto key = *reinterpret_cast<const std::uint32_t*>(nodePtr + 0x8);
        if (key == typeHash) {
            return *reinterpret_cast<const void* const*>(nodePtr + 0x10);
        }
        nodeIdx = *reinterpret_cast<const std::size_t*>(nodePtr);
    }
    return nullptr;
}

std::uint32_t enttFindDenseIndex(const void* storage, std::uint32_t entityId, bool& found) {
    found = false;
    if (!storage) return 0;

    const auto sparseBegin = readMem<std::uintptr_t>(storage, 0x8);
    const auto sparseEnd = readMem<std::uintptr_t>(storage, 0x10);
    if (!sparseBegin || sparseEnd <= sparseBegin) return 0;

    const std::size_t pageIdx = (entityId >> 11) & 0x7F;
    const std::size_t pageCount = (sparseEnd - sparseBegin) / sizeof(void*);
    if (pageIdx >= pageCount) return 0;

    const auto pagePtr = *reinterpret_cast<const std::uintptr_t*>(sparseBegin + pageIdx * sizeof(void*));
    if (!pagePtr) return 0;

    const std::size_t slot = entityId & 0x7FF;
    const std::uint32_t dense = *reinterpret_cast<const std::uint32_t*>(pagePtr + slot * sizeof(std::uint32_t));
    if (((dense ^ entityId) & 0xFFFC0000u) != 0) return 0;
    if ((dense & 0x3FFFFu) >= 0x3FFFEu) return 0;

    found = true;
    return dense & 0x3FFFFu;
}

const void* enttGetComponentPtr(const void* entityContext, std::uint32_t typeHash, std::size_t stride) {
    if (!entityContext) return nullptr;
    const std::uint32_t entityId = readMem<std::uint32_t>(entityContext, 0x10);
    const void* storage = enttFindStorage(entityContext, typeHash);
    bool found = false;
    const std::uint32_t denseIdx = enttFindDenseIndex(storage, entityId, found);
    if (!found) return nullptr;

    const auto packedPages = readMem<std::uintptr_t>(storage, 0x50);
    const auto packedEnd = readMem<std::uintptr_t>(storage, 0x58);
    if (!packedPages || packedEnd <= packedPages) return nullptr;

    const std::size_t pageIdx = (denseIdx >> 7) & 0x7FF;
    const std::size_t packedPageCount = (packedEnd - packedPages) / sizeof(void*);
    if (pageIdx >= packedPageCount) return nullptr;

    const std::size_t elemIdx = denseIdx & 0x7F;
    const auto page = *reinterpret_cast<const std::uintptr_t*>(packedPages + pageIdx * sizeof(void*));
    if (!page) return nullptr;

    return reinterpret_cast<const void*>(page + elemIdx * stride);
}

std::string readBlockId(const void* blockPtr) {
    if (!blockPtr) return "minecraft:air";
    const auto& o = off();
    const void* blockType = readMem<const void*>(blockPtr, o.Block_mBlockType);
    if (!blockType) return "minecraft:air";
    // Direct std::string* cast at BlockType_mNameInfo + NameInfo_mFullName + HashedString_mString.
    // This matches the verified Presence Footsteps 1.26.62.1 reference exactly —
    // no variant HashedString handling is needed for block name lookups on 26.62.
    const auto* nameStr = reinterpret_cast<const std::string*>(
        reinterpret_cast<const std::byte*>(blockType) +
        o.BlockType_mNameInfo + o.NameInfo_mFullName + o.HashedString_mString);
    if (!nameStr || nameStr->empty()) return "minecraft:air";
    return *nameStr;
}

bool isBlockSolidBlocking(const void* blockPtr) {
    if (!blockPtr) return false;
    return readMem<std::uint8_t>(blockPtr, off().Block_mIsSolidBlocking) != 0;
}

const void* callBlockSourceGetBlock(void* bs, const RawBlockPos& pos, std::size_t vtableSlot) {
    if (!bs) return nullptr;
    void** vt = *reinterpret_cast<void***>(bs);
    if (!vt || !vt[vtableSlot]) return nullptr;
    using Fn = const void* (*)(void*, const RawBlockPos&);
    return reinterpret_cast<Fn>(vt[vtableSlot])(bs, pos);
}

void populateBlockFlags(drip::BlockSnapshot& snap) {
    const std::string& id = snap.id;
    snap.isAir = (id == "minecraft:air" || id == "minecraft:cave_air" || id == "minecraft:void_air");
    snap.isWater = (id == "minecraft:water" || id == "minecraft:flowing_water");
    snap.isLava = (id == "minecraft:lava" || id == "minecraft:flowing_lava");
    snap.isLiquid = snap.isWater || snap.isLava;
    // isSolidBlocking was already set by isBlockSolidBlocking() before this call.
}

class BedrockWorldView final : public drip::WorldView {
public:
    BedrockWorldView(void* blockSource, std::uint64_t tick)
        : bs_(blockSource), tick_(tick) {}

    drip::BlockSnapshot getBlock(const drip::BlockPos& pos) const override {
        drip::BlockSnapshot snap;
        if (!bs_) return snap;

        const auto& o = off();
        RawBlockPos rp{pos.x, pos.y, pos.z};
        const void* block = gBlockSourceGetBlock
                                ? gBlockSourceGetBlock(bs_, rp)
                                : callBlockSourceGetBlock(bs_, rp, o.VTable_BlockSource_getBlock);
        if (!block) return snap;

        snap.id = readBlockId(block);
        snap.isSolidBlocking = isBlockSolidBlocking(block);
        populateBlockFlags(snap);

        // Check extra layer (waterlogging!) so waterlogged dripstone is handled.
        if (!snap.isAir && !snap.isWater) {
            const void* extra = callBlockSourceGetBlock(bs_, rp, o.VTable_BlockSource_getExtraBlock);
            if (extra) {
                std::string extraId = readBlockId(extra);
                if (extraId == "minecraft:water" || extraId == "minecraft:flowing_water") {
                    snap.isWaterlogged = true;
                }
            }
        }
        return snap;
    }

    std::uint64_t getGameTick() const override { return tick_; }

private:
    void* bs_;
    std::uint64_t tick_;
};

// Read the local player's feet position from the StateVectorComponent.
drip::Vec3 readActorPosition(void* actor) {
    if (!actor) return {};
    const auto& o = off();
    if (const void* svc = readMem<const void*>(actor, o.Actor_mStateVectorComponent)) {
        return readMem<drip::Vec3>(svc, 0x00);
    }
    return {};
}

} // namespace

GameBridge& GameBridge::get() {
    static GameBridge instance;
    return instance;
}

bool GameBridge::installHooks(const ResolvedSignatures& sigs,
                              TickCallback onTick,
                              ResetCallback onReset,
                              SuppressionPredicate suppressNear) {
    sigs_ = sigs;
    gOffsets = &offsetsForAbi(sigs.abi);
    onTick_ = std::move(onTick);
    onReset_ = std::move(onReset);
    suppressNear_ = std::move(suppressNear);

    gGetLocalPlayer = reinterpret_cast<FnClientGetLocalPlayer>(sigs.clientInstanceGetLocalPlayer);
    gBlockSourceGetBlock = reinterpret_cast<FnBlockSourceGetBlock>(sigs.blockSourceGetBlock);

    if (sigs.normalTick) {
        normalTickHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.normalTick),
            reinterpret_cast<void*>(&hookNormalTick),
            reinterpret_cast<void**>(&gOrigNormalTick));
    }
    if (sigs.clientInstanceUpdate) {
        clientUpdateHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.clientInstanceUpdate),
            reinterpret_cast<void*>(&hookClientInstanceUpdate),
            reinterpret_cast<void**>(&gOrigClientUpdate));
    }
    if (sigs.levelInit) {
        levelInitHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.levelInit),
            reinterpret_cast<void*>(&hookLevelInit),
            reinterpret_cast<void**>(&gOrigLevelInit));
    }
    if (sigs.levelDtor) {
        levelDtorHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.levelDtor),
            reinterpret_cast<void*>(&hookLevelDtor),
            reinterpret_cast<void**>(&gOrigLevelDtor));
    }
    if (sigs.soundEnginePlay) {
        // Lowest priority so other audio mods execute first.
        soundPlayHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.soundEnginePlay),
            reinterpret_cast<void*>(&hookSoundEnginePlay),
            reinterpret_cast<void**>(&gOrigSoundPlay),
            pl::memory::HookPriority::Lowest);
    }
    if (sigs.soundEnginePlayOptions) {
        soundPlayOptionsHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(sigs.soundEnginePlayOptions),
            reinterpret_cast<void*>(&hookSoundEnginePlayOptions),
            reinterpret_cast<void**>(&gOrigSoundPlayOptions),
            pl::memory::HookPriority::Lowest);
    }

    return normalTickHook_.installed();
}

void GameBridge::uninstallHooks() {
    soundPlayOptionsHook_.reset();
    soundPlayHook_.reset();
    normalTickHook_.reset();
    clientUpdateHook_.reset();
    levelInitHook_.reset();
    levelDtorHook_.reset();
    clientInstance_.store(nullptr, std::memory_order_release);
    currentLevel_.store(nullptr, std::memory_order_release);
    soundEngine_.store(nullptr, std::memory_order_release);
}

void GameBridge::handleClientInstanceUpdate(void* clientInstance, bool) {
    clientInstance_.store(clientInstance, std::memory_order_release);
}

void GameBridge::handleLevelInit(void* level) {
    currentLevel_.store(level, std::memory_order_release);
    tickCounter_.store(0, std::memory_order_release);
    if (onReset_) onReset_();
}

void GameBridge::handleLevelDtor(void* level) {
    void* cur = currentLevel_.load(std::memory_order_acquire);
    if (cur == level) {
        currentLevel_.store(nullptr, std::memory_order_release);
        if (onReset_) onReset_();
    }
}

void GameBridge::handleNormalTick(void* actor) {
    if (!actor || !onTick_) return;

    // Only drive drips once per tick from the local player's NormalTick.
    void* ci = clientInstance_.load(std::memory_order_acquire);
    if (ci && gGetLocalPlayer) {
        void* localPlayer = gGetLocalPlayer(ci);
        if (localPlayer != actor) return;
    }

    const auto& o = off();
    void* dimension = readMem<void*>(actor, o.Actor_mDimension);
    if (!dimension) return;
    void* blockSource = readMem<void*>(dimension, o.Dimension_mBlockSource);
    if (!blockSource) return;
    void* level = readMem<void*>(actor, o.Actor_mLevel);
    if (level) currentLevel_.store(level, std::memory_order_release);

    const std::uint64_t tick = tickCounter_.fetch_add(1, std::memory_order_relaxed) + 1;
    BedrockWorldView world(blockSource, tick);

    drip::Vec3 playerFeet = readActorPosition(actor);
    // The StateVectorComponent stores the eye/feet origin; drips are scanned
    // around the feet so the range matches the player's standing position.
    playerFeet.y -= 1.62f; // eye height -> feet

    onTick_(world, playerFeet);
}

void GameBridge::captureSoundEngine(void* soundEngine) {
    if (soundEngine) {
        soundEngine_.store(soundEngine, std::memory_order_release);
    }
}

bool GameBridge::dispatchSoundEvent(const std::string& soundEventName,
                                    const drip::Vec3& pos,
                                    float volume,
                                    float pitch) {
    if (soundEventName.empty()) return false;
    void* se = soundEngine_.load(std::memory_order_acquire);
    if (!se || !gOrigSoundPlay) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 5) {
            pl::log::Logger::getOrCreate("DripSounds").warn(
                "dispatchSoundEvent({}): SoundEngine unavailable (captured={}, playResolved={})",
                soundEventName, se != nullptr, gOrigSoundPlay != nullptr);
        }
        return false;
    }

    // Call the original (unhooked) SoundEngine::play directly. This plays the
    // vanilla dripstone drip sound using the game's own audio, matching the
    // original Java mod exactly, and bypasses our sound hook so our own drip is
    // never suppressed. The game's separate native drip playback is suppressed
    // separately via shouldSuppressVanillaSound + hasRecentDripNear.
    //
    // Bedrock registers vanilla sound events under bare keys (e.g.
    // "drip.water.pointed_dripstone" in sound definitions). Try the name as
    // given first; if the engine returns no handle, retry with an explicit
    // "minecraft:" prefix so either registration style resolves.
    std::uint64_t handle =
        gOrigSoundPlay(se, soundEventName, pos, volume, pitch, nullptr, nullptr);
    if (handle == 0 && soundEventName.find(':') == std::string::npos) {
        handle = gOrigSoundPlay(se, "minecraft:" + soundEventName, pos, volume, pitch,
                                nullptr, nullptr);
    }
    if (handle == 0) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 5) {
            pl::log::Logger::getOrCreate("DripSounds").warn(
                "dispatchSoundEvent({}): SoundEngine returned no handle (event may be "
                "unregistered on this build)",
                soundEventName);
        }
    }
    return handle != 0;
}

bool GameBridge::shouldSuppressVanillaSound(const std::string& name, const drip::Vec3& pos) {
    if (!suppressNear_) return false;

    std::string_view sv(name);
    if (sv.starts_with("minecraft:")) {
        sv.remove_prefix(10);
    }

    // Suppress vanilla drip sounds only when a DripSounds drip was just played
    // nearby, so we never double up with the game's own drip audio.
    const bool isVanillaDrip =
        sv.find("dripstone") != std::string_view::npos ||
        sv.find("drip_") != std::string_view::npos ||
        sv.ends_with(".drip") ||
        sv == "drip.water" ||
        sv == "drip.lava";

    if (!isVanillaDrip) return false;

    const bool suppress = suppressNear_(pos);
    if (suppress) {
        // Rate-limited: proves on-device that native drip sounds exist and are
        // being muted because our own playback was recorded as successful.
        static std::atomic<int> sCount{0};
        const int n = sCount.fetch_add(1, std::memory_order_relaxed);
        if (n < 5 || (n % 50) == 0) {
            pl::log::Logger::getOrCreate("DripSounds").info(
                "suppressed native drip sound '{}' at ({:.1f}, {:.1f}, {:.1f}) [#{}]",
                name, pos.x, pos.y, pos.z, n + 1);
        }
    }
    return suppress;
}

} // namespace drip::core
