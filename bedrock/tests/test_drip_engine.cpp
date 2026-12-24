// Host test suite for the DripSounds Bedrock drip engine. Validates dripstone
// detection, drip-chance gating, scan range/count multipliers, the sound
// registry, and config round-tripping without the game or FMOD.
#include "drip/DripConfig.hpp"
#include "drip/DripEngine.hpp"
#include "drip/DripScanner.hpp"
#include "drip/SoundRegistry.hpp"
#include "drip/Types.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int gFailures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++gFailures;
    } else {
        std::cout << "ok  : " << msg << "\n";
    }
}

// A mock world: a map of BlockPos -> block id. Everything else is air.
struct MockWorld : drip::WorldView {
    std::unordered_map<std::uint64_t, std::string> blocks;

    drip::BlockSnapshot getBlock(const drip::BlockPos& pos) const override {
        drip::BlockSnapshot snap;
        snap.id = "minecraft:air";
        snap.isAir = true;
        auto it = blocks.find(pos.x * 73856093u ^ pos.y * 19349663u ^ pos.z * 83492791u);
        // Use a simple pack to avoid collisions in tests.
        std::uint64_t key = (static_cast<std::uint64_t>(pos.x + 1024) << 32) |
                            (static_cast<std::uint64_t>(pos.y + 1024) << 16) |
                            static_cast<std::uint64_t>(pos.z + 1024);
        it = blocks.find(key);
        if (it == blocks.end()) return snap;
        snap.id = it->second;
        snap.isAir = false;
        if (snap.id == "minecraft:water" || snap.id == "minecraft:flowing_water") {
            snap.isWater = true;
            snap.isLiquid = true;
        } else if (snap.id == "minecraft:lava" || snap.id == "minecraft:flowing_lava") {
            snap.isLava = true;
            snap.isLiquid = true;
        } else {
            snap.isSolidBlocking = true;
        }
        return snap;
    }

    std::uint64_t getGameTick() const override { return 0; }
};

std::uint64_t pack(int x, int y, int z) {
    return (static_cast<std::uint64_t>(x + 1024) << 32) |
           (static_cast<std::uint64_t>(y + 1024) << 16) |
           static_cast<std::uint64_t>(z + 1024);
}

// A mock audio backend that records what was played, so we can verify the
// engine dispatches the vanilla drip sound events (matching the original mod).
// soundResult/eventResult control success so tests can exercise the fallback
// and suppression-on-success logic.
struct MockAudioBackend : drip::IAudioBackend {
    std::vector<std::string> playedFiles;
    std::vector<std::string> playedEvents;
    std::vector<drip::Vec3> playedPositions;
    bool soundResult = true;
    bool eventResult = true;

    bool playSound(const std::string& filePath, const drip::Vec3& pos,
                   float, float, bool) override {
        playedFiles.push_back(filePath);
        playedPositions.push_back(pos);
        return soundResult;
    }
    bool playEventSound(const std::string& eventName, const drip::Vec3& pos,
                        float, float, bool) override {
        playedEvents.push_back(eventName);
        playedPositions.push_back(pos);
        return eventResult;
    }
};

void testDripstoneDetection() {
    check(drip::DripScanner::isDripstone({"minecraft:dripstone_block", true, false, false, false, false, false}),
          "recognizes minecraft:dripstone_block");
    check(drip::DripScanner::isDripstone({"minecraft:some_dripstone_variant", true, false, false, false, false, false}),
          "recognizes ids containing dripstone");
    check(!drip::DripScanner::isDripstone({"minecraft:stone", true, false, false, false, false, false}),
          "ignores non-dripstone blocks");
}

void testWaterDripDetected() {
    MockWorld world;
    // A dense field of dripstone+water around the player so random sampling
    // reliably hits (a single block in a 33^3 volume is rarely sampled, which
    // is faithful to Java but flaky for a deterministic test).
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
        }
    }

    drip::DripConfig config;
    config.dripChance = 1; // always drip
    config.blockAnimateRangeMultiplier = 1.0;
    config.blockAnimateCountMultiplier = 1.0;

    drip::DripScanner scanner;
    std::mt19937 rng(12345);
    drip::Vec3 feet(0.5f, 64.0f, 0.5f);

    // Run several ticks; with dripChance=1 every hit should produce a water drip.
    bool foundWater = false;
    for (int i = 0; i < 5; ++i) {
        auto events = scanner.scan(world, feet, config, rng);
        for (const auto& e : events) {
            if (e.kind == drip::DripKind::Water) foundWater = true;
        }
    }
    check(foundWater, "water dripstone with water above produces water drip events");
}

void testLavaDripNeedsNonLavaBelow() {
    MockWorld world;
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:lava";
            world.blocks[pack(x, 63, z)] = "minecraft:stone"; // solid below -> drip sounds
        }
    }

    drip::DripConfig config;
    config.dripChance = 1;

    drip::DripScanner scanner;
    std::mt19937 rng(7);
    drip::Vec3 feet(0.5f, 64.0f, 0.5f);

    bool foundLava = false;
    for (int i = 0; i < 5; ++i) {
        auto events = scanner.scan(world, feet, config, rng);
        for (const auto& e : events) {
            if (e.kind == drip::DripKind::Lava) foundLava = true;
        }
    }
    check(foundLava, "lava dripstone over solid produces lava drip events");

    // Lava over lava should NOT drip (matches MixinFallAndLandParticle).
    MockWorld world2;
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world2.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world2.blocks[pack(x, 65, z)] = "minecraft:lava";
            world2.blocks[pack(x, 63, z)] = "minecraft:lava";
        }
    }

    bool foundLava2 = false;
    for (int i = 0; i < 5; ++i) {
        auto events = scanner.scan(world2, feet, config, rng);
        for (const auto& e : events) {
            if (e.kind == drip::DripKind::Lava) foundLava2 = true;
        }
    }
    check(!foundLava2, "lava dripstone over lava does NOT drip");
}

void testDripChanceGating() {
    MockWorld world;
    // A wall of dripstone+water so many samples hit.
    for (int x = -8; x <= 8; ++x) {
        for (int z = -8; z <= 8; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
        }
    }

    drip::DripConfig config;
    config.dripChance = 100; // very rare (1/100)
    config.blockAnimateRangeMultiplier = 1.0;
    config.blockAnimateCountMultiplier = 1.0;

    drip::DripScanner scanner;
    std::mt19937 rng(999);
    drip::Vec3 feet(0.5f, 64.0f, 0.5f);

    int totalDrips = 0;
    for (int i = 0; i < 200; ++i) {
        auto events = scanner.scan(world, feet, config, rng);
        totalDrips += static_cast<int>(events.size());
    }
    // With 1/100 chance and hundreds of dripstone hits per tick, we should still
    // see some drips, but far fewer than the number of dripstone blocks.
    check(totalDrips > 0 && totalDrips < 200 * 17 * 17,
          "dripChance=100 produces rare drips (got " + std::to_string(totalDrips) + ")");
}

void testRangeMultiplier() {
    MockWorld world;
    // A dense wall of dripstone+water at x=40 (outside the default 16-block
    // range, inside the 64-block 4x range). Spanning the full z-range makes it
    // reliably hit when in range despite the large sampled volume.
    for (int z = -64; z <= 64; ++z) {
        world.blocks[pack(40, 64, z)] = "minecraft:dripstone_block";
        world.blocks[pack(40, 65, z)] = "minecraft:water";
    }

    drip::DripConfig config;
    config.dripChance = 1;
    config.blockAnimateRangeMultiplier = 1.0; // 16 blocks -> should NOT reach x=40

    drip::DripScanner scanner;
    std::mt19937 rng(5);
    drip::Vec3 feet(0.5f, 64.0f, 0.5f);

    bool foundDefault = false;
    for (int i = 0; i < 20; ++i) {
        auto events = scanner.scan(world, feet, config, rng);
        for (const auto& e : events) if (e.kind == drip::DripKind::Water) foundDefault = true;
    }
    check(!foundDefault, "default range does not reach a dripstone 40 blocks away");

    config.blockAnimateRangeMultiplier = 4.0; // 64 blocks -> should reach x=40
    bool foundWide = false;
    for (int i = 0; i < 50; ++i) {
        auto events = scanner.scan(world, feet, config, rng);
        for (const auto& e : events) if (e.kind == drip::DripKind::Water) foundWide = true;
    }
    check(foundWide, "4x range reaches a dripstone 40 blocks away");
}

void testCountMultiplier() {
    MockWorld world;
    for (int x = -8; x <= 8; ++x) {
        for (int z = -8; z <= 8; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
        }
    }

    drip::DripConfig config;
    config.dripChance = 1;
    config.blockAnimateRangeMultiplier = 1.0;
    config.blockAnimateCountMultiplier = 0.0; // no samples

    drip::DripScanner scanner;
    std::mt19937 rng(3);
    drip::Vec3 feet(0.5f, 64.0f, 0.5f);

    auto events0 = scanner.scan(world, feet, config, rng);
    check(events0.empty(), "count multiplier 0 produces no drips");

    config.blockAnimateCountMultiplier = 1.0;
    auto events1 = scanner.scan(world, feet, config, rng);
    check(!events1.empty(), "count multiplier 1 produces drips");
}

void testSoundRegistry() {
    drip::SoundRegistry registry;
    const std::filesystem::path root =
        std::filesystem::current_path() / "assets" / "waterdripsound";
    bool ok = registry.loadFromFile(root / "sounds.json", root / "sounds", "waterdripsound");
    check(ok, "sounds.json loads");
    check(registry.hasEvent("drip.water"), "drip.water event present");
    check(registry.hasEvent("drip.lava"), "drip.lava event present");
    check(registry.hasEvent("drip.water_cauldron"), "drip.water_cauldron event present");
    check(registry.hasEvent("drip.lava_cauldron"), "drip.lava_cauldron event present");

    std::mt19937 rng(11);
    const drip::SoundVariant* water = registry.pickRandom("drip.water", rng);
    const drip::SoundVariant* lava = registry.pickRandom("drip.lava", rng);
    check(water != nullptr && !water->filePath.empty(), "water variant resolves to a file");
    check(lava != nullptr && !lava->filePath.empty(), "lava variant resolves to a file");
    check(std::filesystem::exists(water->filePath), "water variant file exists on disk");
    check(std::filesystem::exists(lava->filePath), "lava variant file exists on disk");
}

void testConfigDefaults() {
    drip::DripConfig config;
    check(config.enabled, "config enabled defaults to true");
    check(std::abs(config.volume - 0.3) < 1e-9, "config volume defaults to 0.3");
    check(config.dripChance == 10, "config dripChance defaults to 10");
    check(config.useDripstoneSounds, "config useDripstoneSounds defaults to true");
    check(config.useVanillaDripSound == false, "config useVanillaDripSound defaults to false (real FSB audio)");
    check(config.soundCategory == "ambient", "config soundCategory defaults to ambient");
    check(std::abs(config.blockAnimateRangeMultiplier - 1.0) < 1e-9, "range multiplier defaults to 1.0");
    check(std::abs(config.blockAnimateCountMultiplier - 1.0) < 1e-9, "count multiplier defaults to 1.0");
    check(config.isActive(), "config is active by default");
}

void testVanillaDropSound() {
    // Build a dense dripstone+water field around the player so drips fire.
    MockWorld world;
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
        }
    }

    drip::DripConfig config;
    config.dripChance = 1;
    config.volume = 1.0;
    config.useVanillaDripSound = true; // vanilla-event fallback mode

    MockAudioBackend backend;
    drip::DripEngine engine;
    engine.configure(config);
    engine.setAudioBackend(&backend);
    engine.loadSounds(std::filesystem::current_path() / "assets");

    // Drive several ticks. With vanilla mode, the engine should dispatch the
    // vanilla dripstone drip water event (matching the original mod).
    for (int i = 0; i < 5; ++i) {
        engine.onFrame(world, drip::Vec3(0.5f, 64.0f, 0.5f));
    }

    bool playedVanillaWater = false;
    for (const auto& ev : backend.playedEvents) {
        // Bedrock's real event name (the Java name does not exist in Bedrock).
        if (ev == "drip.water.pointed_dripstone") playedVanillaWater = true;
    }
    check(playedVanillaWater, "vanilla mode dispatches Bedrock drip.water.pointed_dripstone");
    check(backend.playedFiles.empty(), "vanilla mode does not play custom files");

    // Now flip to custom-file mode (the default) and verify it plays the real
    // DripSounds FSB audio via FMOD instead of vanilla events.
    config.useVanillaDripSound = false;
    MockAudioBackend backend2;
    drip::DripEngine engine2;
    engine2.configure(config);
    engine2.setAudioBackend(&backend2);
    engine2.loadSounds(std::filesystem::current_path() / "assets");
    for (int i = 0; i < 5; ++i) {
        engine2.onFrame(world, drip::Vec3(0.5f, 64.0f, 0.5f));
    }
    check(backend2.playedEvents.empty(), "custom mode does not dispatch vanilla events");
    check(!backend2.playedFiles.empty(), "custom mode plays custom sound files");
    bool playedFsb = false;
    for (const auto& f : backend2.playedFiles) {
        if (f.size() >= 4 && f.compare(f.size() - 4, 4, ".fsb") == 0) playedFsb = true;
    }
    check(playedFsb, "custom mode plays FSB (FMOD Studio Bank) audio files");
}

// Dense dripstone+water field used by the playback/suppression tests.
void buildDripField(MockWorld& world) {
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
        }
    }
}

void testVanillaFallbackWhenCustomFails() {
    // Default mode is the bundled FSB audio. If FMOD playback fails (system
    // not captured, CreateSound rejects the file, ...), the engine must fall
    // back to the Bedrock vanilla drip event so a drip is still audible.
    MockWorld world;
    buildDripField(world);

    drip::DripConfig config;
    config.dripChance = 1;
    config.volume = 1.0;
    config.useVanillaDripSound = false; // custom-FSB default mode

    MockAudioBackend backend;
    backend.soundResult = false; // FMOD playback fails
    backend.eventResult = true;  // vanilla dispatch works

    drip::DripEngine engine;
    engine.configure(config);
    engine.setAudioBackend(&backend);
    engine.loadSounds(std::filesystem::current_path() / "assets");

    for (int i = 0; i < 5; ++i) {
        engine.onFrame(world, drip::Vec3(0.5f, 64.0f, 0.5f));
    }

    check(!backend.playedFiles.empty(), "custom playback attempted before fallback");
    bool fellBack = false;
    for (const auto& ev : backend.playedEvents) {
        if (ev == "drip.water.pointed_dripstone") fellBack = true;
    }
    check(fellBack, "falls back to Bedrock vanilla event when FMOD playback fails");
    check(engine.hasRecentDripNear({0.5f, 64.0f, 0.5f}),
          "suppression recorded when fallback playback succeeded");
}

void testNoSuppressionWhenAllPlaybackFails() {
    // When EVERY playback path fails, nothing may be recorded for suppression
    // — otherwise the game's own native drip sound gets muted too and the
    // player hears nothing at all (the original no-sound bug).
    MockWorld world;
    buildDripField(world);

    drip::DripConfig config;
    config.dripChance = 1;
    config.volume = 1.0;
    config.useVanillaDripSound = false;

    MockAudioBackend backend;
    backend.soundResult = false; // FMOD playback fails
    backend.eventResult = false; // vanilla dispatch also fails

    drip::DripEngine engine;
    engine.configure(config);
    engine.setAudioBackend(&backend);
    engine.loadSounds(std::filesystem::current_path() / "assets");

    for (int i = 0; i < 5; ++i) {
        engine.onFrame(world, drip::Vec3(0.5f, 64.0f, 0.5f));
    }

    check(!backend.playedFiles.empty(), "custom playback attempted");
    check(!backend.playedEvents.empty(), "vanilla fallback attempted");
    check(!engine.hasRecentDripNear({0.5f, 64.0f, 0.5f}),
          "no suppression recorded when every playback failed");
}

void testCauldronDripVariants() {
    // Water above the dripstone and a cauldron below -> the cauldron drip
    // variant (Bedrock: cauldron_drip.water.pointed_dripstone).
    MockWorld world;
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            world.blocks[pack(x, 64, z)] = "minecraft:dripstone_block";
            world.blocks[pack(x, 65, z)] = "minecraft:water";
            world.blocks[pack(x, 63, z)] = "minecraft:water_cauldron";
        }
    }

    drip::DripConfig config;
    config.dripChance = 1;
    config.volume = 1.0;
    config.useVanillaDripSound = true;

    MockAudioBackend backend;
    drip::DripEngine engine;
    engine.configure(config);
    engine.setAudioBackend(&backend);
    engine.loadSounds(std::filesystem::current_path() / "assets");

    for (int i = 0; i < 5; ++i) {
        engine.onFrame(world, drip::Vec3(0.5f, 64.0f, 0.5f));
    }

    bool cauldronEvent = false;
    bool plainEvent = false;
    for (const auto& ev : backend.playedEvents) {
        if (ev == "cauldron_drip.water.pointed_dripstone") cauldronEvent = true;
        if (ev == "drip.water.pointed_dripstone") plainEvent = true;
    }
    check(cauldronEvent, "vanilla mode uses cauldron_drip.water.pointed_dripstone into a cauldron");
    check(!plainEvent, "cauldron drips do not use the plain landing event");
}

void testEngineReset() {
    drip::DripEngine engine;
    engine.reset();
    // After reset, no recent drips near origin.
    check(!engine.hasRecentDripNear({0.0f, 0.0f, 0.0f}), "engine reports no drips after reset");
}

} // namespace

int main() {
    std::cout << "Running DripSounds engine tests...\n";
    testDripstoneDetection();
    testWaterDripDetected();
    testLavaDripNeedsNonLavaBelow();
    testDripChanceGating();
    testRangeMultiplier();
    testCountMultiplier();
    testSoundRegistry();
    testConfigDefaults();
    testVanillaDropSound();
    testVanillaFallbackWhenCustomFails();
    testNoSuppressionWhenAllPlaybackFails();
    testCauldronDripVariants();
    testEngineReset();

    if (gFailures == 0) {
        std::cout << "\nAll tests passed.\n";
        return 0;
    }
    std::cerr << "\n" << gFailures << " test(s) failed.\n";
    return 1;
}
