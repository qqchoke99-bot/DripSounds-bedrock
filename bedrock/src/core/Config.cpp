#include "core/Config.hpp"
#include "core/Version.hpp"

#include <nlohmann/json.hpp>
#include <pl/ModMenu.hpp>
#include <pl/ModMenuConfig.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>

namespace drip::core {

namespace {
using json = nlohmann::json;

inline constexpr const char* kModuleId = "waterdripsound.main";

// Map the config "volume" (0..1 float, matching the Java mod) to a menu
// percentage and back.
int volumeToPercent(double v) {
    return static_cast<int>(std::clamp(v * 100.0, 0.0, 100.0));
}
double percentToVolume(int p) {
    return std::clamp(p / 100.0, 0.0, 1.0);
}

bool parseBool(std::string_view v) {
    return v == "true" || v == "1" || v == "yes" || v == "on";
}

double parseDoubleClamped(std::string_view v, double lo, double hi, double fallback) {
    if (v.empty()) return fallback;
    std::string s(v);
    char* end = nullptr;
    double val = std::strtod(s.c_str(), &end);
    if (end == s.c_str()) return fallback;
    return std::clamp(val, lo, hi);
}

int parseIntClamped(std::string_view v, int lo, int hi, int fallback) {
    if (v.empty()) return fallback;
    std::string s(v);
    char* end = nullptr;
    long val = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str()) return fallback;
    return static_cast<int>(std::clamp<long>(val, lo, hi));
}

std::string categoryToStr(const std::string& c) { return c; }
} // namespace

ConfigManager& ConfigManager::get() {
    static ConfigManager instance;
    return instance;
}

void ConfigManager::initialize(const std::filesystem::path& configDir, const std::string& modId) {
    modId_ = modId;
    std::error_code ec;
    std::filesystem::create_directories(configDir, ec);
    configFile_ = configDir / "config.json";
    load();
}

void ConfigManager::load() {
    if (configFile_.empty()) return;
    std::ifstream in(configFile_);
    if (!in.is_open()) {
        save();
        return;
    }

    json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;

    auto readBool = [&](const char* k, bool& dst) {
        if (j.contains(k) && j[k].is_boolean()) dst = j[k].get<bool>();
    };

    readBool("enabled", config_.enabled);
    readBool("useDripstoneSounds", config_.useDripstoneSounds);
    readBool("useVanillaDripSound", config_.useVanillaDripSound);

    if (j.contains("volume") && j["volume"].is_number()) {
        config_.volume = std::clamp(j["volume"].get<double>(), 0.0, 1.0);
    }
    if (j.contains("dripChance") && j["dripChance"].is_number_integer()) {
        config_.dripChance = std::clamp(j["dripChance"].get<int>(), 1, 100);
    }
    if (j.contains("soundCategory") && j["soundCategory"].is_string()) {
        config_.soundCategory = j["soundCategory"].get<std::string>();
    }
    if (j.contains("blockAnimateRangeMultiplier") && j["blockAnimateRangeMultiplier"].is_number()) {
        config_.blockAnimateRangeMultiplier =
            std::clamp(j["blockAnimateRangeMultiplier"].get<double>(), 0.25, 4.0);
    }
    if (j.contains("blockAnimateCountMultiplier") && j["blockAnimateCountMultiplier"].is_number()) {
        config_.blockAnimateCountMultiplier =
            std::clamp(j["blockAnimateCountMultiplier"].get<double>(), 0.0, 16.0);
    }
}

void ConfigManager::save() const {
    if (configFile_.empty()) return;
    json j{
        {"enabled", config_.enabled},
        {"volume", config_.volume},
        {"dripChance", config_.dripChance},
        {"useDripstoneSounds", config_.useDripstoneSounds},
        {"useVanillaDripSound", config_.useVanillaDripSound},
        {"soundCategory", config_.soundCategory},
        {"blockAnimateRangeMultiplier", config_.blockAnimateRangeMultiplier},
        {"blockAnimateCountMultiplier", config_.blockAnimateCountMultiplier},
    };
    std::ofstream out(configFile_);
    if (out.is_open()) {
        out << j.dump(2) << '\n';
    }
}

bool ConfigManager::applyKeyValue(std::string_view key, std::string_view value) {
    if (key == "enabled") config_.enabled = parseBool(value);
    else if (key == "volume") config_.volume = percentToVolume(parseIntClamped(value, 0, 100, volumeToPercent(config_.volume)));
    else if (key == "dripChance") config_.dripChance = parseIntClamped(value, 1, 100, config_.dripChance);
    else if (key == "useDripstoneSounds") config_.useDripstoneSounds = parseBool(value);
    else if (key == "useVanillaDripSound") config_.useVanillaDripSound = parseBool(value);
    else if (key == "soundCategory") config_.soundCategory = std::string(value);
    else if (key == "blockAnimateRangeMultiplier")
        config_.blockAnimateRangeMultiplier = parseDoubleClamped(value, 0.25, 4.0, config_.blockAnimateRangeMultiplier);
    else if (key == "blockAnimateCountMultiplier")
        config_.blockAnimateCountMultiplier = parseDoubleClamped(value, 0.0, 16.0, config_.blockAnimateCountMultiplier);
    else return false;

    save();
    return true;
}

void ConfigManager::registerMenu() {
    pl::modmenu::ModuleBuilder builder(kModuleId, std::string(Name));
    builder.description(std::string(Description))
        .modId(modId_)
        .defaultEnabled(config_.enabled)
        .hideInHudEditor(true)
        .onToggle([](std::string_view, bool enabled) {
            auto& mgr = ConfigManager::get();
            mgr.config().enabled = enabled;
            mgr.save();
        })
        .onConfigChanged([](std::string_view, std::string_view key, std::string_view value) {
            ConfigManager::get().applyKeyValue(key, value);
        });

    builder.config("enabled", "Enable Drip Sounds", pl::modmenu::ConfigType::Toggle,
                   config_.enabled ? "true" : "false")
        .config("volume", "Volume", pl::modmenu::ConfigType::SliderInt,
                std::to_string(volumeToPercent(config_.volume)), "0", "100")
        .config("dripChance", "Drip Chance (One in N)", pl::modmenu::ConfigType::SliderInt,
                std::to_string(config_.dripChance), "1", "100")
        .config("useDripstoneSounds", "Vanilla Drip Randomization", pl::modmenu::ConfigType::Toggle,
                config_.useDripstoneSounds ? "true" : "false")
        .config("useVanillaDripSound", "Vanilla Drop Sound (Fallback)", pl::modmenu::ConfigType::Toggle,
                config_.useVanillaDripSound ? "true" : "false")
        .config("soundCategory", "Sound Category", pl::modmenu::ConfigType::Text,
                categoryToStr(config_.soundCategory))
        .config("blockAnimateRangeMultiplier", "Dripstone Range Multiplier", pl::modmenu::ConfigType::Text,
                std::to_string(config_.blockAnimateRangeMultiplier))
        .config("blockAnimateCountMultiplier", "Dripstone Count Multiplier", pl::modmenu::ConfigType::Text,
                std::to_string(config_.blockAnimateCountMultiplier));

    (void)builder.registerModule();

    // Rich Mod Menu V2 categorized schema.
    using namespace pl::modmenu;
    ConfigSchemaBuilder schema;
    schema.defaultCategory("general")
        .category("general", "General", "Toggle and tune DripSounds drip playback.")
        .category("dripstone", "Dripstone", "Control dripstone particle scan range and count.");

    schema.node(ConfigNodeV2{
        .id = "enabled", .key = "enabled", .category = "general",
        .title = "Enable Drip Sounds", .description = "Master toggle for the mod.",
        .type = ConfigControlTypeV2::Toggle,
        .defaultValue = config_.enabled ? "true" : "false",
    });
    schema.node(ConfigNodeV2{
        .id = "volume", .key = "volume", .category = "general",
        .title = "Volume", .description = "Volume of drip sounds (0-100%).",
        .type = ConfigControlTypeV2::SliderInt,
        .defaultValue = std::to_string(volumeToPercent(config_.volume)),
        .minValue = "0", .maxValue = "100", .step = "1", .unit = "%",
    });
    schema.node(ConfigNodeV2{
        .id = "dripChance", .key = "dripChance", .category = "general",
        .title = "Drip Chance (One in N)", .description = "Probability a dripstone drips each tick. Lower = more frequent.",
        .type = ConfigControlTypeV2::SliderInt,
        .defaultValue = std::to_string(config_.dripChance),
        .minValue = "1", .maxValue = "100", .step = "1",
    });
    schema.node(ConfigNodeV2{
        .id = "useDripstoneSounds", .key = "useDripstoneSounds", .category = "general",
        .title = "Vanilla Drip Randomization", .description = "Scale volume by rand*0.7+0.3, matching vanilla dripstone drips.",
        .type = ConfigControlTypeV2::Toggle,
        .defaultValue = config_.useDripstoneSounds ? "true" : "false",
    });
    schema.node(ConfigNodeV2{
        .id = "useVanillaDripSound", .key = "useVanillaDripSound", .category = "general",
        .title = "Vanilla Drop Sound (Fallback)",
        .description = "Play the vanilla dripstone drip sounds instead of the bundled DripSounds audio. Off (default) plays the real original-mod FSB audio.",
        .type = ConfigControlTypeV2::Toggle,
        .defaultValue = config_.useVanillaDripSound ? "true" : "false",
    });
    schema.node(ConfigNodeV2{
        .id = "soundCategory", .key = "soundCategory", .category = "general",
        .title = "Sound Category", .description = "Audio category: ambient, blocks, players, master, etc.",
        .type = ConfigControlTypeV2::Choice, .choiceStyle = ConfigChoiceStyleV2::Dropdown,
        .defaultValue = config_.soundCategory,
        .options = {
            {"ambient", "Ambient", "Default; full volume."},
            {"blocks", "Blocks", "Block-related audio."},
            {"players", "Players", "Player-related audio."},
            {"master", "Master", "Master audio bus."},
            {"music", "Music", "Music bus (attenuated)."},
            {"records", "Records", "Jukebox records (attenuated)."},
            {"voices", "Voices", "Voice/chat audio (attenuated)."},
        },
    });
    schema.node(ConfigNodeV2{
        .id = "blockAnimateRangeMultiplier", .key = "blockAnimateRangeMultiplier", .category = "dripstone",
        .title = "Dripstone Range Multiplier", .description = "Scan radius around the player (1x = 16 blocks, up to 4x).",
        .type = ConfigControlTypeV2::SliderInt,
        .defaultValue = std::to_string(static_cast<int>(std::round(config_.blockAnimateRangeMultiplier * 4))),
        .minValue = "1", .maxValue = "16", .step = "1", .unit = "x4",
        .advanced = true,
    });
    schema.node(ConfigNodeV2{
        .id = "blockAnimateCountMultiplier", .key = "blockAnimateCountMultiplier", .category = "dripstone",
        .title = "Dripstone Count Multiplier", .description = "Number of dripstone checks per tick (1x = 667, up to 16x).",
        .type = ConfigControlTypeV2::SliderInt,
        .defaultValue = std::to_string(static_cast<int>(std::round(config_.blockAnimateCountMultiplier * 4))),
        .minValue = "0", .maxValue = "64", .step = "1", .unit = "x4",
        .advanced = true,
    });

    (void)pl::modmenu::setConfigSchemaJson(kModuleId, schema.toJson());
}

void ConfigManager::unregisterMenu() {
    pl::modmenu::clearConfigSchema(kModuleId);
    pl::modmenu::unregisterModule(kModuleId);
}

} // namespace drip::core
