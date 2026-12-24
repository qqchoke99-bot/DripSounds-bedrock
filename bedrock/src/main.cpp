#include "core/Runtime.hpp"

#include <pl/Mod.hpp>

class DripSoundsMod {
public:
    bool load(pl::mod::ModContext& context) {
        return drip::core::Runtime::get().load(context);
    }

    bool enable(pl::mod::ModContext& context) {
        return drip::core::Runtime::get().enable(context);
    }

    bool disable(pl::mod::ModContext& context) {
        return drip::core::Runtime::get().disable(context);
    }

    bool unload(pl::mod::ModContext& context) {
        return drip::core::Runtime::get().unload(context);
    }
};

PL_REGISTER_MOD(DripSoundsMod, DripSoundsMod{})
