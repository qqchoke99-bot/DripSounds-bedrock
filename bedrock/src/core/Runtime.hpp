#pragma once

#include "drip/DripEngine.hpp"

#include <pl/Mod.hpp>

#include <memory>
#include <mutex>

namespace drip::core {

class Runtime {
public:
    static Runtime& get();

    bool load(pl::mod::ModContext& context);
    bool enable(pl::mod::ModContext& context);
    bool disable(pl::mod::ModContext& context);
    bool unload(pl::mod::ModContext& context);

private:
    Runtime() = default;

    bool loaded_ = false;
    bool enabled_ = false;
    std::mutex engineMutex_;
    drip::DripEngine engine_;
};

} // namespace drip::core
