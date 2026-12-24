#pragma once

#include "drip/DripConfig.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace drip::core {

class ConfigManager {
public:
    static ConfigManager& get();

    void initialize(const std::filesystem::path& configDir, const std::string& modId);
    void load();
    void save() const;
    void registerMenu();
    void unregisterMenu();

    drip::DripConfig& config() { return config_; }
    const drip::DripConfig& config() const { return config_; }

    bool applyKeyValue(std::string_view key, std::string_view value);

private:
    ConfigManager() = default;

    std::filesystem::path configFile_;
    std::string modId_;
    drip::DripConfig config_;
};

} // namespace drip::core
