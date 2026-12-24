#pragma once

#include "core/BedrockAbi.hpp"

#include <cstdint>

namespace drip::core {

struct ResolvedSignatures {
    BedrockAbi abi = BedrockAbi::Unknown;

    uintptr_t normalTick = 0;
    uintptr_t levelInit = 0;
    uintptr_t levelDtor = 0;
    uintptr_t clientInstanceUpdate = 0;
    uintptr_t clientInstanceGetLocalPlayer = 0;
    uintptr_t blockSourceGetBlock = 0;
    uintptr_t soundEnginePlay = 0;
    uintptr_t soundEnginePlayOptions = 0;

    bool resolveAll();
};

} // namespace drip::core
