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

    // NOTE: The SoundEngine (11SoundEngine) is resolved ONLY via RTTI vtable
    // resolution (resolveVtableSlotsExact below), never via byte-signature scan.
    // Signature patterns for SoundEngine::play / play(PlaySoundOptions) are
    // version-specific and unstable; scanning for them on a 26.62 binary with
    // 26.70 patterns causes false matches and hooks installed at wrong
    // addresses -> memory corruption -> SIGABRT. This matches the verified
    // Presence Footsteps 1.26.62.1 reference exactly.
    const std::vector<std::string> batch{
        kSigNormalTick,
        kSigLevelInit62,
        kSigLevelDtor,
        kSigClientInstanceUpdate,
        kSigClientInstanceGetLocalPlayer,
        kSigBlockSourceGetBlock,
        kSigItemStackBaseGetRawNameId62,
    };

    auto resolved = pl::memory::resolveSignatures(batch, kModule);
    auto get = [&](const std::string& sig) -> uintptr_t {
        auto it = resolved.find(sig);
        return it == resolved.end() ? 0 : it->second;
    };

    normalTick = get(kSigNormalTick);
    levelInit = get(kSigLevelInit62);
    levelDtor = get(kSigLevelDtor);
    clientInstanceUpdate = get(kSigClientInstanceUpdate);
    clientInstanceGetLocalPlayer = get(kSigClientInstanceGetLocalPlayer);
    blockSourceGetBlock = get(kSigBlockSourceGetBlock);

    // Resolve the SoundEngine RTTI vtable slots (play at slot 2, play(PlaySoundOptions) at slot 3).
    // This is the ONLY way the SoundEngine is resolved — matching the verified
    // Presence Footsteps 1.26.62.1 reference. Byte-signature scanning for
    // SoundEngine methods is version-specific and causes false matches on
    // mismatched builds, leading to hooks at wrong addresses and SIGABRT.
    uintptr_t rttiPlay = 0;
    uintptr_t rttiPlayOptions = 0;
    if (!resolveVtableSlotsExact("11SoundEngine", rttiPlay, rttiPlayOptions)) {
        // Fallback to the preloader's vtable function resolver if our exact
        // resolver fails (same fallback chain as the PF62 reference).
        soundEnginePlay = pl::memory::resolveVtableFunction("11SoundEngine", 2, kModule);
        soundEnginePlayOptions = pl::memory::resolveVtableFunction("11SoundEngine", 3, kModule);
    } else {
        soundEnginePlay = rttiPlay;
        soundEnginePlayOptions = rttiPlayOptions;
    }

    // This port targets ONLY Bedrock 1.26.62.1 (explicitly NOT 26.70). The ABI
    // is fixed at 26.62; there is no 26.70 fallback. (Previously a failed RTTI
    // resolution could wrongly select a 26.70 offset table, applying mismatched
    // offsets to a 26.62 binary and causing a native SIGABRT crash.)
    abi = BedrockAbi::V1_26_62;

    return normalTick != 0;
}

} // namespace drip::core
