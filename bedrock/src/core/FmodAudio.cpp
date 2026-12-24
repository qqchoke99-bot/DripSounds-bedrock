#include "core/FmodAudio.hpp"

#include <pl/Logger.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <dlfcn.h>

namespace drip::core {

namespace {

using FMOD_RESULT = int;

pl::log::Logger& fmodLog() {
    return pl::log::Logger::getOrCreate("DripSounds");
}

struct FmodVector {
    float x;
    float y;
    float z;
};

constexpr unsigned int kFmodDefault = 0x00000000u;
constexpr unsigned int kFmodLoopOff = 0x00000001u;
constexpr unsigned int kFmod2D = 0x00000008u;
constexpr unsigned int kFmod3D = 0x00000010u;
constexpr unsigned int kFmod3DLinearRolloff = 0x00200000u;

using FnSystemCreate = FMOD_RESULT (*)(void** system, unsigned int headerversion);
using FnSystemInit = FMOD_RESULT (*)(void* system, int maxchannels, unsigned int flags, void* extradriverdata);
using FnSystemUpdate = FMOD_RESULT (*)(void* system);
using FnSystemCreateSound = FMOD_RESULT (*)(void* system, const char* name_or_data, unsigned int mode, void* exinfo, void** sound);
using FnSystemPlaySound = FMOD_RESULT (*)(void* system, void* sound, void* channelgroup, int paused, void** channel);
using FnSystemCreateChannelGroup = FMOD_RESULT (*)(void* system, const char* name, void** channelgroup);
using FnSystemGetMasterChannelGroup = FMOD_RESULT (*)(void* system, void** channelgroup);
using FnChannelGroupAddGroup = FMOD_RESULT (*)(void* group, void* child, int propagatedspclock, void** connection);
using FnChannelGroupRelease = FMOD_RESULT (*)(void* group);
using FnSoundRelease = FMOD_RESULT (*)(void* sound);
using FnSoundSetMode = FMOD_RESULT (*)(void* sound, unsigned int mode);
using FnSoundSetLoopCount = FMOD_RESULT (*)(void* sound, int loopcount);
using FnSoundSet3DMinMaxDistance = FMOD_RESULT (*)(void* sound, float min, float max);
using FnChannelSetPaused = FMOD_RESULT (*)(void* channel, int paused);
using FnChannelSetMode = FMOD_RESULT (*)(void* channel, unsigned int mode);
using FnChannelSetLoopCount = FMOD_RESULT (*)(void* channel, int loopcount);
using FnChannelSetVolume = FMOD_RESULT (*)(void* channel, float volume);
using FnChannelSetPitch = FMOD_RESULT (*)(void* channel, float pitch);
using FnChannelSet3DAttributes = FMOD_RESULT (*)(void* channel, const FmodVector* pos, const FmodVector* vel);
using FnChannelSet3DMinMaxDistance = FMOD_RESULT (*)(void* channel, float min, float max);

FnSystemCreate gOrigCreate = nullptr;
FnSystemInit gOrigInit = nullptr;
FnSystemUpdate gOrigUpdate = nullptr;

FnSystemCreateSound gCreateSound = nullptr;
FnSystemPlaySound gPlaySound = nullptr;
FnSystemCreateChannelGroup gCreateChannelGroup = nullptr;
FnSystemGetMasterChannelGroup gGetMasterChannelGroup = nullptr;
FnChannelGroupAddGroup gAddGroup = nullptr;
FnChannelGroupRelease gReleaseGroup = nullptr;
FnSoundRelease gReleaseSound = nullptr;
FnSoundSetMode gSoundSetMode = nullptr;
FnSoundSetLoopCount gSoundSetLoopCount = nullptr;
FnSoundSet3DMinMaxDistance gSoundSet3DMinMax = nullptr;
FnChannelSetPaused gChannelSetPaused = nullptr;
FnChannelSetMode gChannelSetMode = nullptr;
FnChannelSetLoopCount gChannelSetLoopCount = nullptr;
FnChannelSetVolume gChannelSetVolume = nullptr;
FnChannelSetPitch gChannelSetPitch = nullptr;
FnChannelSet3DAttributes gChannelSet3DAttr = nullptr;
FnChannelSet3DMinMaxDistance gChannelSet3DMinMax = nullptr;

FMOD_RESULT hookSystemCreate(void** system, unsigned int headerversion) {
    FMOD_RESULT res = gOrigCreate ? gOrigCreate(system, headerversion) : -1;
    if (res == 0 && system && *system) {
        FmodAudioBackend::get().onFmodSystemReady(*system);
    }
    return res;
}

FMOD_RESULT hookSystemInit(void* system, int maxchannels, unsigned int flags, void* extradriverdata) {
    FMOD_RESULT res = gOrigInit ? gOrigInit(system, maxchannels, flags, extradriverdata) : -1;
    if (res == 0 && system) {
        FmodAudioBackend::get().onFmodSystemReady(system);
    }
    return res;
}

FMOD_RESULT hookSystemUpdate(void* system) {
    if (system) {
        auto& backend = FmodAudioBackend::get();
        if (!backend.hasSystem()) {
            backend.onFmodSystemReady(system);
        }
    }
    return gOrigUpdate ? gOrigUpdate(system) : 0;
}

template <typename Fn>
void resolveSym(void* handle, const char* name, Fn& out) {
    out = reinterpret_cast<Fn>(dlsym(handle, name));
}

} // namespace

FmodAudioBackend& FmodAudioBackend::get() {
    static FmodAudioBackend instance;
    return instance;
}

bool FmodAudioBackend::initialize(bool allowLoad) {
    if (!fmodHandle_) {
        fmodHandle_ = dlopen("libfmod.so", RTLD_NOLOAD);
        if (!fmodHandle_ && allowLoad) {
            fmodHandle_ = dlopen("libfmod.so", RTLD_LAZY | RTLD_GLOBAL);
        }
    }
    if (!fmodHandle_) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 3) {
            fmodLog().warn("dlopen(libfmod.so) failed (allowLoad={}); custom drip audio "
                           "will be silent and only the vanilla-event fallback can play",
                           allowLoad);
        }
        return false;
    }

    void* symCreate = dlsym(fmodHandle_, "FMOD_System_Create");
    // Hook the full C++ FMOD::System methods rather than the 12-byte C thunk
    // wrappers, whose neighbors sit immediately after 12 bytes and get
    // overwritten by 16-byte AArch64 detours.
    void* symInit = dlsym(fmodHandle_, "_ZN4FMOD6System4initEijPv");
    void* symUpdate = dlsym(fmodHandle_, "_ZN4FMOD6System6updateEv");

    resolveSym(fmodHandle_, "FMOD_System_CreateSound", gCreateSound);
    resolveSym(fmodHandle_, "FMOD_System_PlaySound", gPlaySound);
    resolveSym(fmodHandle_, "FMOD_System_CreateChannelGroup", gCreateChannelGroup);
    resolveSym(fmodHandle_, "FMOD_System_GetMasterChannelGroup", gGetMasterChannelGroup);
    resolveSym(fmodHandle_, "FMOD_ChannelGroup_AddGroup", gAddGroup);
    resolveSym(fmodHandle_, "FMOD_ChannelGroup_Release", gReleaseGroup);
    resolveSym(fmodHandle_, "FMOD_Sound_Release", gReleaseSound);
    resolveSym(fmodHandle_, "FMOD_Sound_SetMode", gSoundSetMode);
    resolveSym(fmodHandle_, "FMOD_Sound_SetLoopCount", gSoundSetLoopCount);
    resolveSym(fmodHandle_, "FMOD_Sound_Set3DMinMaxDistance", gSoundSet3DMinMax);
    resolveSym(fmodHandle_, "FMOD_Channel_SetPaused", gChannelSetPaused);
    resolveSym(fmodHandle_, "FMOD_Channel_SetMode", gChannelSetMode);
    resolveSym(fmodHandle_, "FMOD_Channel_SetLoopCount", gChannelSetLoopCount);
    resolveSym(fmodHandle_, "FMOD_Channel_SetVolume", gChannelSetVolume);
    resolveSym(fmodHandle_, "FMOD_Channel_SetPitch", gChannelSetPitch);
    resolveSym(fmodHandle_, "FMOD_Channel_Set3DAttributes", gChannelSet3DAttr);
    resolveSym(fmodHandle_, "FMOD_Channel_Set3DMinMaxDistance", gChannelSet3DMinMax);

    if (symCreate && !createHook_.installed()) {
        createHook_ = pl::memory::HookHandle(
            symCreate,
            reinterpret_cast<pl::memory::FuncPtr>(&hookSystemCreate),
            reinterpret_cast<pl::memory::FuncPtr*>(&gOrigCreate));
    }
    if (symInit && !initHook_.installed()) {
        initHook_ = pl::memory::HookHandle(
            symInit,
            reinterpret_cast<pl::memory::FuncPtr>(&hookSystemInit),
            reinterpret_cast<pl::memory::FuncPtr*>(&gOrigInit));
    }
    if (symUpdate && !updateHook_.installed()) {
        updateHook_ = pl::memory::HookHandle(
            symUpdate,
            reinterpret_cast<pl::memory::FuncPtr>(&hookSystemUpdate),
            reinterpret_cast<pl::memory::FuncPtr*>(&gOrigUpdate));
    }

    const bool hooksOk = createHook_.installed() && initHook_.installed() &&
                         updateHook_.installed();
    const bool callsOk = gCreateSound != nullptr && gPlaySound != nullptr;
    if ((!hooksOk || !callsOk) ) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 3) {
            fmodLog().warn(
                "FMOD setup incomplete: hooks(create={},init={},update={}) "
                "calls(createSound={}, playSound={})",
                createHook_.installed(), initHook_.installed(),
                updateHook_.installed(), gCreateSound != nullptr,
                gPlaySound != nullptr);
        }
    }
    return callsOk;
}

void FmodAudioBackend::onFmodSystemReady(void* system) {
    void* prev = fmodSystem_.exchange(system, std::memory_order_acq_rel);
    if (prev != system) {
        // First capture proves the FMOD hooks fired; a later change means the
        // game recreated its audio system (cache must be rebuilt).
        if (!prev) {
            fmodLog().info("FMOD system captured at {}", static_cast<const void*>(system));
        } else {
            fmodLog().info("FMOD system changed {} -> {}; sound cache cleared",
                           static_cast<const void*>(prev),
                           static_cast<const void*>(system));
        }
        std::lock_guard<std::mutex> lock(mutex_);
        clearSoundCache();
    }
}

void* FmodAudioBackend::getOrCreateSound(void* sys, const std::string& filePath, bool is3D) {
    const std::string cacheKey = (is3D ? "3d:" : "2d:") + filePath;
    if (auto it = soundCache_.find(cacheKey); it != soundCache_.end()) {
        return it->second;
    }

    if (!gCreateSound) return nullptr;
    // FMOD_DEFAULT (0x0) selects in-memory sample decoding; do NOT set 0x2
    // (FMOD_LOOP_NORMAL) which would loop every drip forever.
    unsigned int mode = kFmodDefault | kFmodLoopOff |
                        (is3D ? kFmod3D : kFmod2D);

    void* sound = nullptr;
    const FMOD_RESULT createRes =
        gCreateSound(sys, filePath.c_str(), mode, nullptr, &sound);
    if (createRes != 0 || !sound) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 8) {
            fmodLog().warn("FMOD CreateSound failed (res={}) for {}; falling back to the "
                           "vanilla drip event",
                           static_cast<int>(createRes), filePath);
        }
        return nullptr;
    }
    if (gSoundSetMode) {
        gSoundSetMode(sound, mode);
    }
    if (gSoundSetLoopCount) {
        gSoundSetLoopCount(sound, 0);
    }
    if (is3D && gSoundSet3DMinMax) {
        gSoundSet3DMinMax(sound, 1.0f, 16.0f);
    }

    soundCache_.emplace(cacheKey, sound);
    return sound;
}

bool FmodAudioBackend::playSound(const std::string& filePath,
                                 const drip::Vec3& pos,
                                 float volume,
                                 float pitch,
                                 bool isMono) {
    return playSoundWithResult(filePath, pos, volume, pitch, isMono);
}

bool FmodAudioBackend::playSoundWithResult(const std::string& filePath,
                                           const drip::Vec3& pos,
                                           float volume,
                                           float pitch,
                                           bool isMono) {
    void* sys = fmodSystem_.load(std::memory_order_acquire);
    if (!sys || !gPlaySound) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 5) {
            fmodLog().warn("playSound skipped: FMOD system {} (hooks not fired yet?) "
                           "/ PlaySound symbol {}",
                           sys ? "captured" : "NOT captured",
                           gPlaySound ? "resolved" : "missing");
        }
        return false;
    }

    const float clampedVol = std::clamp(volume, 0.0f, 2.0f);
    // Match Minecraft OpenAL pitch clamp [0.5f, 2.0f]
    const float clampedPitch = std::clamp(pitch, 0.5f, 2.0f);
    if (clampedVol <= 0.001f) return false;

    // Position all world drips in 3D so FMOD audio-physics mods can inspect
    // 3D attributes and apply occlusion/reverb.
    const bool use3D = isMono || true;

    std::lock_guard<std::mutex> lock(mutex_);
    void* sound = getOrCreateSound(sys, filePath, use3D);
    if (!sound) return false; // CreateSound failure already logged (rate-limited)

    void* channel = nullptr;
    const FMOD_RESULT playRes =
        gPlaySound(sys, sound, nullptr /* master channel group */, 1 /* paused */, &channel);
    if (playRes != 0 || !channel) {
        static std::atomic<int> sWarned{0};
        if (sWarned.fetch_add(1, std::memory_order_relaxed) < 5) {
            fmodLog().warn("FMOD PlaySound failed (res={}) for {}",
                           static_cast<int>(playRes), filePath);
        }
        return false;
    }

    const unsigned int mode = kFmodDefault | kFmodLoopOff |
                              (use3D ? kFmod3D : kFmod2D);
    if (gChannelSetMode) {
        gChannelSetMode(channel, mode);
    }
    if (gChannelSetLoopCount) {
        gChannelSetLoopCount(channel, 0);
    }
    if (use3D) {
        if (gChannelSet3DAttr) {
            FmodVector fpos{pos.x, pos.y, pos.z};
            FmodVector fvel{0.0f, 0.0f, 0.0f};
            gChannelSet3DAttr(channel, &fpos, &fvel);
        }
        if (gChannelSet3DMinMax) {
            gChannelSet3DMinMax(channel, 1.0f, 16.0f);
        }
    }
    if (gChannelSetVolume) {
        gChannelSetVolume(channel, clampedVol);
    }
    if (gChannelSetPitch) {
        gChannelSetPitch(channel, clampedPitch);
    }
    if (gChannelSetPaused) {
        const FMOD_RESULT unpauseRes = gChannelSetPaused(channel, 0 /* unpause */);
        if (unpauseRes != 0) {
            static std::atomic<int> sWarned{0};
            if (sWarned.fetch_add(1, std::memory_order_relaxed) < 5) {
                fmodLog().warn("FMOD unpause failed (res={}) for {}",
                               static_cast<int>(unpauseRes), filePath);
            }
            return false;
        }
    }

    // One success line proves the whole FMOD chain (system capture ->
    // CreateSound -> PlaySound -> unpause) works on this device.
    static std::atomic<bool> sLoggedSuccess{false};
    if (!sLoggedSuccess.exchange(true, std::memory_order_relaxed)) {
        fmodLog().info("first FMOD drip playback succeeded: {}", filePath);
    }
    return true;
}

void FmodAudioBackend::clearSoundCache() {
    if (gReleaseSound) {
        for (auto& [_, snd] : soundCache_) {
            if (snd) gReleaseSound(snd);
        }
    }
    soundCache_.clear();
}

void FmodAudioBackend::shutdown() {
    createHook_.reset();
    initHook_.reset();
    updateHook_.reset();
    std::lock_guard<std::mutex> lock(mutex_);
    clearSoundCache();
    fmodSystem_.store(nullptr, std::memory_order_release);
}

} // namespace drip::core
