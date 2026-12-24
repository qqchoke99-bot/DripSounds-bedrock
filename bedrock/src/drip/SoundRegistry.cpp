#include "drip/SoundRegistry.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>

namespace drip {

namespace {
using json = nlohmann::json;

// Resolve a "namespace:relative/path" entry to an absolute file under
// soundsRootDir. We try a few common audio extensions so users can ship
// either .wav or .ogg assets without editing the JSON.
std::filesystem::path resolveSoundPath(const std::filesystem::path& root,
                                       const std::string& namespaced,
                                       const std::string& expectedNamespace) {
    std::string_view sv(namespaced);
    if (!expectedNamespace.empty()) {
        const std::string nsPrefix = expectedNamespace + ":";
        if (sv.starts_with(nsPrefix)) {
            sv.remove_prefix(nsPrefix.size());
        }
    }
    if (sv.find(':') != std::string_view::npos) {
        // Strip any leading namespace that isn't ours.
        std::size_t colon = sv.find(':');
        sv.remove_prefix(colon + 1);
    }
    if (sv.empty()) return {};

    std::filesystem::path rel(sv.begin(), sv.end());
    std::filesystem::path direct = root / rel;
    if (std::filesystem::exists(direct)) return direct;

    // Try with audio extensions appended. FSB (FMOD Studio Bank) is the
    // format the bundled DripSounds audio ships in; FMOD's core API
    // (FMOD_System_CreateSound) loads FSB directly from the file path.
    for (const char* ext : {".fsb", ".wav", ".ogg", ".mp3"}) {
        std::filesystem::path withExt = direct;
        if (withExt.extension().empty()) {
            withExt += ext;
            if (std::filesystem::exists(withExt)) return withExt;
        } else {
            std::filesystem::path alt = direct;
            alt.replace_extension(ext);
            if (std::filesystem::exists(alt)) return alt;
        }
    }
    return {};
}
} // namespace

bool SoundRegistry::loadFromFile(const std::filesystem::path& soundsJsonPath,
                                 const std::filesystem::path& soundsRootDir,
                                 const std::string& expectedNamespace) {
    events_.clear();

    std::ifstream in(soundsJsonPath);
    if (!in.is_open()) return false;
    std::stringstream ss;
    ss << in.rdbuf();

    json root = json::parse(ss.str(), nullptr, false);
    if (!root.is_object()) return false;

    for (auto it = root.begin(); it != root.end(); ++it) {
        const auto& entry = it.value();
        if (!entry.is_object()) continue;
        if (!entry.contains("sounds") || !entry["sounds"].is_array()) continue;

        std::vector<SoundVariant> variants;
        for (const auto& soundEntry : entry["sounds"]) {
            if (!soundEntry.is_string()) continue;
            std::string namespaced = soundEntry.get<std::string>();
            std::filesystem::path path = resolveSoundPath(soundsRootDir, namespaced, expectedNamespace);
            if (path.empty()) continue;
            SoundVariant v;
            v.filePath = path.string();
            if (entry.contains("volume") && entry["volume"].is_number()) {
                v.volume = entry["volume"].get<float>();
            }
            if (entry.contains("pitch") && entry["pitch"].is_number()) {
                v.pitch = entry["pitch"].get<float>();
            }
            variants.push_back(std::move(v));
        }
        if (!variants.empty()) {
            events_.emplace(it.key(), std::move(variants));
        }
    }
    return !events_.empty();
}

const SoundVariant* SoundRegistry::pickRandom(const std::string& eventName,
                                              std::mt19937& rng) const {
    auto it = events_.find(eventName);
    if (it == events_.end() || it->second.empty()) return nullptr;
    std::uniform_int_distribution<std::size_t> dist(0, it->second.size() - 1);
    return &it->second[dist(rng)];
}

} // namespace drip
