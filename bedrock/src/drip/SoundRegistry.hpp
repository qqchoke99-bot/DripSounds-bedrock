#pragma once

#include "drip/Types.hpp"

#include <filesystem>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace drip {

struct SoundVariant {
    std::string filePath; // absolute path to the audio file (.wav/.ogg)
    float volume = 1.0f;
    float pitch = 1.0f;
};

// Loads a Bedrock-style sounds.json and resolves each "namespace:path" entry
// to an absolute file path under the sounds root directory.
class SoundRegistry {
public:
    bool loadFromFile(const std::filesystem::path& soundsJsonPath,
                      const std::filesystem::path& soundsRootDir,
                      const std::string& expectedNamespace);

    // Pick a random variant for an event (e.g. "drip.water", "drip.lava").
    const SoundVariant* pickRandom(const std::string& eventName, std::mt19937& rng) const;

    bool hasEvent(const std::string& eventName) const {
        return events_.find(eventName) != events_.end();
    }
    std::size_t eventCount() const { return events_.size(); }

private:
    std::unordered_map<std::string, std::vector<SoundVariant>> events_;
};

} // namespace drip
