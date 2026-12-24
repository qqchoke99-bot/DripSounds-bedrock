#include "core/Signatures.hpp"

#include <pl/memory/Signature.hpp>
#include <pl/memory/Vtable.hpp>

#include <cstring>
#include <elf.h>
#include <link.h>
#include <string>
#include <string_view>
#include <vector>

namespace drip::core {

namespace {

struct MemRange {
    uintptr_t start = 0;
    uintptr_t end = 0;
    bool executable = false;
};

struct ModuleSegments {
    std::vector<MemRange> dataRanges; // PF_R && !PF_X
    std::vector<MemRange> execRanges; // PF_R && PF_X
};

bool endsWithPath(const char* path, std::string_view suffix) {
    if (!path) return false;
    std::string_view sv(path);
    if (sv == suffix) return true;
    return sv.size() > suffix.size() &&
           sv[sv.size() - suffix.size() - 1] == '/' &&
           sv.ends_with(suffix);
}

int collectModuleSegmentsCb(struct dl_phdr_info* info, size_t, void* data) {
    if (!info || !endsWithPath(info->dlpi_name, "libminecraftpe.so")) {
        return 0;
    }
    auto* out = static_cast<ModuleSegments*>(data);
    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD || (ph.p_flags & PF_R) == 0 || ph.p_filesz == 0) continue;
        uintptr_t start = static_cast<uintptr_t>(info->dlpi_addr + ph.p_vaddr);
        uintptr_t end = start + static_cast<uintptr_t>(ph.p_filesz);
        if ((ph.p_flags & PF_X) != 0) {
            out->execRanges.push_back({start, end, true});
        } else {
            out->dataRanges.push_back({start, end, false});
        }
    }
    return 1;
}

bool isExecutableAddr(const ModuleSegments& segs, uintptr_t addr) {
    for (const auto& r : segs.execRanges) {
        if (addr >= r.start && addr < r.end) return true;
    }
    return false;
}

uintptr_t readPtr(uintptr_t addr) {
    uintptr_t val = 0;
    std::memcpy(&val, reinterpret_cast<const void*>(addr), sizeof(val));
    return val;
}

// Exact Itanium RTTI vtable resolver immune to substring collisions.
bool resolveVtableSlotsExact(std::string_view rttiName,
                             uintptr_t& outSlot2,
                             uintptr_t& outSlot3) {
    ModuleSegments segs;
    dl_iterate_phdr(collectModuleSegmentsCb, &segs);
    if (segs.dataRanges.empty() || segs.execRanges.empty()) return false;

    const size_t nameLen = rttiName.size();
    std::vector<uintptr_t> typeNameCandidates;

    for (const auto& range : segs.dataRanges) {
        if (range.end - range.start < nameLen + 1) continue;
        const auto* base = reinterpret_cast<const char*>(range.start);
        const size_t size = range.end - range.start;
        size_t pos = 0;
        while (pos + nameLen + 1 <= size) {
            const void* hit = std::memchr(base + pos, rttiName[0], size - pos - nameLen);
            if (!hit) break;
            size_t idx = static_cast<const char*>(hit) - base;
            if (std::memcmp(base + idx, rttiName.data(), nameLen) == 0 &&
                base[idx + nameLen] == '\0' &&
                (idx == 0 || base[idx - 1] == '\0')) {
                typeNameCandidates.push_back(range.start + idx);
            }
            pos = idx + 1;
        }
    }

    for (uintptr_t typeNameAddr : typeNameCandidates) {
        std::vector<uintptr_t> typeInfoCandidates;
        for (const auto& range : segs.dataRanges) {
            uintptr_t addr = (range.start + sizeof(uintptr_t) - 1) & ~(sizeof(uintptr_t) - 1);
            while (addr + sizeof(uintptr_t) * 2 <= range.end) {
                if (readPtr(addr + sizeof(uintptr_t)) == typeNameAddr) {
                    typeInfoCandidates.push_back(addr);
                }
                addr += sizeof(uintptr_t);
            }
        }

        for (uintptr_t tiAddr : typeInfoCandidates) {
            for (const auto& range : segs.dataRanges) {
                uintptr_t addr = (range.start + sizeof(uintptr_t) - 1) & ~(sizeof(uintptr_t) - 1);
                while (addr + sizeof(uintptr_t) * 6 <= range.end) {
                    if (readPtr(addr) == 0 && readPtr(addr + sizeof(uintptr_t)) == tiAddr) {
                        const uintptr_t vptr = addr + sizeof(uintptr_t) * 2;
                        const uintptr_t s0 = readPtr(vptr + 0 * sizeof(uintptr_t));
                        const uintptr_t s1 = readPtr(vptr + 1 * sizeof(uintptr_t));
                        const uintptr_t s2 = readPtr(vptr + 2 * sizeof(uintptr_t));
                        const uintptr_t s3 = readPtr(vptr + 3 * sizeof(uintptr_t));
                        if (isExecutableAddr(segs, s2) && isExecutableAddr(segs, s3) &&
                            s2 != s0 && s2 != s1 && s3 != s0 && s3 != s1) {
                            outSlot2 = s2;
                            outSlot3 = s3;
                            return true;
                        }
                    }
                    addr += sizeof(uintptr_t);
                }
            }
        }
    }
    return false;
}

} // namespace

bool ResolvedSignatures::resolveAll() {
    static constexpr const char* kModule = "libminecraftpe.so";

    static const std::string kSigNormalTick =
        "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 54 D0 3B D5 F3 03 00 AA ? ? ? F9 ? ? ? F8 ? ? ? 39";
    static const std::string kSigLevelInit62 =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? A9 5C D0 3B D5 ? ? ? ? ? ? ? 91";
    static const std::string kSigLevelInit70 =
        "FD 7B BA A9 FC 6F 01 A9 FA 67 02 A9 F8 5F 03 A9 F6 57 04 A9 F4 4F 05 A9 FD 03 00 91 FF 43 08 D1 E1 8F 01 A9 48 D0 3B D5 ? ? ? ? ? ? ? 91 E5 A3 00 A9 F3 03 00 AA ? ? 40 F9";
    static const std::string kSigLevelDtor =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 ? ? ? ? ? ? ? 91 ? ? ? F9 F3 03 00 AA ? ? ? 91";
    static const std::string kSigClientInstanceUpdate =
        "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 59 D0 3B D5 ? ? ? 52 F5 03 02 2A";
    static const std::string kSigClientInstanceGetLocalPlayer =
        "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? 91 53 D0 3B D5 E8 03 00 AA ? ? ? 91 ? ? ? F9 ? ? ? 91 ? ? ? F8 ? ? ? ? ? ? ? 91 ? ? ? ? ? ? ? 36 ? ? ? 91 ? ? ? 52 ? ? ? ? ? ? ? ? E0 03 1F AA ? ? ? F9 ? ? ? F8 1F 01 09 EB ? ? ? 54 ? ? ? A9 ? ? ? F9 ? ? ? 91 C0 03 5F D6 ? ? ? ? C0 03 5F D6";
    static const std::string kSigBlockSourceGetBlock =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 ? ? ? F9 ? ? ? F9 ? ? ? B9 ? ? ? 79 1F 01 09 6B ? ? ? 54 ? ? ? 79 F3 03 00 AA 1F 01 09 6B ? ? ? 54 E0 03 00 91";
    static const std::string kSigItemStackBaseGetRawNameId62 =
        "? ? ? A9 ? ? ? A9 FD 03 00 91 F3 03 08 AA ? ? ? F9 ? ? ? A9 ? ? ? F9 ? ? ? B4 ? ? ? F9";
    static const std::string kSigItemStackBaseGetRawNameId70 =
        "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 55 D0 3B D5 F3 03 08 AA ? ? 40 F9 ? ? ? F8 ? ? 40 F9 ? ? 00 A9 ? ? 00 F9 ? ? 00 B4 ? ? 40 F9 ? ? 00 B4 00 A5 40 F9";
    static const std::string kSigSoundEnginePlay =
        "? ? ? D1 E9 23 ? 6D FD 7B ? A9 ? ? ? ? F6 57 ? A9 F4 4F ? A9 FD 43 ? 91 56 D0 3B D5 28 40 20 1E 09 40 20 1E C8 16 40 F9 F3 03 04 AA F4 03 03 AA";
    static const std::string kSigSoundEnginePlayOptions =
        "FF 83 01 D1 E8 13 00 FD FD 7B 03 A9 F6 57 04 A9 F4 4F 05 A9 FD C3 00 91 56 D0 3B D5 C8 16 40 F9 E8 0F 00 F9 ? ? ? 39 E8 00 00 36 00 00 80 92 C8 16 40 F9 E9 0F 40 F9 1F 01 09 EB";

    const std::vector<std::string> batch{
        kSigNormalTick,
        kSigLevelInit62,
        kSigLevelInit70,
        kSigLevelDtor,
        kSigClientInstanceUpdate,
        kSigClientInstanceGetLocalPlayer,
        kSigBlockSourceGetBlock,
        kSigItemStackBaseGetRawNameId62,
        kSigItemStackBaseGetRawNameId70,
        kSigSoundEnginePlay,
        kSigSoundEnginePlayOptions,
    };

    auto resolved = pl::memory::resolveSignatures(batch, kModule);
    auto get = [&](const std::string& sig) -> uintptr_t {
        auto it = resolved.find(sig);
        return it == resolved.end() ? 0 : it->second;
    };

    normalTick = get(kSigNormalTick);
    const uintptr_t levelInit62 = get(kSigLevelInit62);
    const uintptr_t levelInit70 = get(kSigLevelInit70);
    levelDtor = get(kSigLevelDtor);
    clientInstanceUpdate = get(kSigClientInstanceUpdate);
    clientInstanceGetLocalPlayer = get(kSigClientInstanceGetLocalPlayer);
    blockSourceGetBlock = get(kSigBlockSourceGetBlock);

    // ABI detection: 26.70 leaves a distinct level-init / item-stack signature
    // footprint. We also resolve the SoundEngine RTTI vtable (used by the audio
    // hooks) which only exists on the supported builds.
    const uintptr_t rawName62 = get(kSigItemStackBaseGetRawNameId62);
    const uintptr_t rawName70 = get(kSigItemStackBaseGetRawNameId70);

    uintptr_t rttiPlay = 0;
    uintptr_t rttiPlayOptions = 0;
    const bool hasRtti = resolveVtableSlotsExact("11SoundEngine", rttiPlay, rttiPlayOptions);

    soundEnginePlay = rttiPlay;
    soundEnginePlayOptions = rttiPlayOptions;

    if (levelInit70 != 0 || rawName70 != 0 || !hasRtti) {
        abi = BedrockAbi::V1_26_70;
    } else if (levelInit62 != 0 || rawName62 != 0 || hasRtti) {
        abi = BedrockAbi::V1_26_62;
    } else {
#ifdef DRIP_TARGET_26_70
        abi = BedrockAbi::V1_26_70;
#else
        abi = BedrockAbi::V1_26_62;
#endif
    }

    return normalTick != 0;
}

} // namespace drip::core
