#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace drip::core {

// This port targets Minecraft Bedrock 1.26.62.1 (arm64-v8a) for LeviLauncher.
// Offsets below are the verified 1.26.62.1 libminecraftpe.so layout reused from
// the Presence Footsteps Bedrock port. Only V1_26_62 is supported; the struct
// is kept ABI-aware so future 26.7x targets can add a second table.
enum class BedrockAbi {
    Unknown = 0,
    V1_26_62 = 1,
    V1_26_70 = 2,
};

struct BedrockOffsets {
    std::size_t Actor_mEntityContext = 0x8;
    std::size_t Actor_mDimension = 0x1E0;
    std::size_t Actor_mLevel = 0x1F0;
    std::size_t Actor_mCategories = 0x220;
    std::size_t Actor_mStateVectorComponent = 0x228;
    std::size_t Actor_mAABBShapeComponent = 0x230;
    std::size_t Actor_mActorRotationComponent = 0x238;

    std::size_t Level_mActorManager = 0x478;
    std::size_t Dimension_mBlockSource = 208;
    std::size_t Dimension_mWeather = 0x1B8;
    std::size_t Biome_mHash = 400;

    std::size_t Block_mBlockType = 0x68;
    std::size_t Block_mIsSolidBlocking = 0x71;
    std::size_t BlockType_mNameInfo = 0x88;
    std::size_t NameInfo_mFullName = 0x40;
    std::size_t HashedString_mString = 0x8;
    std::size_t HashedString_mVariantIndex = 0x20;
    bool variantHashedString = false;

    std::size_t ActorDefId_stride = 0x88;
    std::size_t ActorDefId_mFullName = 0x48;
    std::size_t ActorDefId_mCanonicalName = 0x60;

    std::size_t ItemStack_mItemCounter = 0x8;
    std::size_t ItemStack_mCount = 0x22;
    std::size_t ItemStack_mValid = 0x23;

    std::size_t VTable_BlockSource_getBlock = 2;
    std::size_t VTable_BlockSource_getExtraBlock = 5;
    std::size_t VTable_BlockSource_getLiquidBlock = 6;
    std::size_t VTable_Container_getItem = 8;
};

inline constexpr BedrockOffsets kOffsets_26_62{};

inline constexpr BedrockOffsets kOffsets_26_70{
    /*Actor_mEntityContext*/ 0x8,
    /*Actor_mDimension*/ 0x1E0,
    /*Actor_mLevel*/ 0x1F0,
    /*Actor_mCategories*/ 0x228,
    /*Actor_mStateVectorComponent*/ 0x230,
    /*Actor_mAABBShapeComponent*/ 0x238,
    /*Actor_mActorRotationComponent*/ 0x240,

    /*Level_mActorManager*/ 0x470,
    /*Dimension_mBlockSource*/ 208,
    /*Dimension_mWeather*/ 0x1B8,
    /*Biome_mHash*/ 400,

    /*Block_mBlockType*/ 0x68,
    /*Block_mIsSolidBlocking*/ 0x71,
    /*BlockType_mNameInfo*/ 0x88,
    /*NameInfo_mFullName*/ 0x48,
    /*HashedString_mString*/ 0x8,
    /*HashedString_mVariantIndex*/ 0x20,
    /*variantHashedString*/ true,

    /*ActorDefId_stride*/ 0x90,
    /*ActorDefId_mFullName*/ 0x48,
    /*ActorDefId_mCanonicalName*/ 0x60,

    /*ItemStack_mItemCounter*/ 0x8,
    /*ItemStack_mCount*/ 0x22,
    /*ItemStack_mValid*/ 0x23,

    /*VTable_BlockSource_getBlock*/ 2,
    /*VTable_BlockSource_getExtraBlock*/ 5,
    /*VTable_BlockSource_getLiquidBlock*/ 6,
    /*VTable_Container_getItem*/ 8,
};

inline constexpr const BedrockOffsets& offsetsForAbi(BedrockAbi abi) {
    switch (abi) {
        case BedrockAbi::V1_26_70:
            return kOffsets_26_70;
        case BedrockAbi::V1_26_62:
        case BedrockAbi::Unknown:
        default:
#ifdef DRIP_TARGET_26_70
            return kOffsets_26_70;
#else
            return kOffsets_26_62;
#endif
    }
}

inline const char* abiName(BedrockAbi abi) {
    switch (abi) {
        case BedrockAbi::V1_26_62: return "1.26.62";
        case BedrockAbi::V1_26_70: return "26.70";
        case BedrockAbi::Unknown:
        default: return "unknown";
    }
}

inline std::string readHashedString(const void* hashedStringPtr, const BedrockOffsets& off) {
    if (!hashedStringPtr) return {};
    const auto* base = reinterpret_cast<const std::byte*>(hashedStringPtr);

    if (!off.variantHashedString) {
        const auto* str = reinterpret_cast<const std::string*>(base + off.HashedString_mString);
        return (str && !str->empty()) ? *str : std::string{};
    }

    std::uint32_t tag = 0;
    std::memcpy(&tag, base + off.HashedString_mVariantIndex, sizeof(tag));

    if (tag == 0u || tag == 2u) {
        const auto* str = reinterpret_cast<const std::string*>(base + off.HashedString_mString);
        return (str && !str->empty()) ? *str : std::string{};
    }
    if (tag == 1u || tag == 3u) {
        const char* ptr = nullptr;
        std::size_t len = 0;
        std::memcpy(&ptr, base + off.HashedString_mString, sizeof(ptr));
        std::memcpy(&len, base + off.HashedString_mString + sizeof(ptr), sizeof(len));
        if (ptr && len > 0 && len < 4096) {
            return std::string(ptr, len);
        }
        return {};
    }
    return {};
}

} // namespace drip::core
