# Drip Sounds for Minecraft Bedrock (Android / LeviLauncher)

A C++20 native port of **[pieking1215's DripSounds](https://github.com/qqchoke99-bot/DripSounds-bedrock)** Java mod, targeting **Minecraft Bedrock Edition 1.26.62.1 (`arm64-v8a`)** on Android via [LeviLauncher](https://github.com/LiteLDev/LeviLaunchroid) (1.7.3+) and [preloader-android](https://github.com/LiteLDev/preloader-android).

It reuses the proven hooking / FMOD / Mod-Menu / packaging infrastructure from the **Presence Footsteps Bedrock** port (targeting **1.26.62.1**, *not* 26.70), but implements a focused **dripstone drip engine** that mirrors the original Java mod's behavior.

## What it does

The Java mod plays the vanilla dripstone drip sound (water/lava) when a dripstone droplet lands, and lets you tune the drip spawn chance and the dripstone particle scan range/count. This port replicates that on Bedrock:

- **Dripstone drip detection** — each tick, the local player's `NormalTick` is hooked and a region around the player is sampled for `minecraft:dripstone_block` with a water/lava source directly above it (mirroring Java's `animateTick` random sampling).
- **Real original-mod drop sound** — by default, drips play the **bundled real DripSounds audio**
  (`.fsb` FMOD Studio Banks from `assets/waterdripsound/sounds/`) through FMOD, the actual original-mod
  audio — the truest match to the original mod's drop sound. The optional `useVanillaDripSound` fallback
  plays the vanilla dripstone drip sound events (`minecraft:pointed_dripstone_drip_water` / `_lava`) through
  the game's `SoundEngine`, matching the original Java mod's `SoundEvents.POINTED_DRIPSTONE_DRIP_WATER/LAVA`.
- **Water & lava drips** — water above a dripstone plays a water drip; lava above plays a lava drip (only when
  landing on a block / non-lava fluid, matching `MixinFallAndLandParticle`).
- **Configurable volume** — `volume` (default `0.3`), with `useDripstoneSounds` applying the vanilla `rand*0.7+0.3` randomization exactly like the Java mod.
- **Drip chance** — `dripChance` ("one in N", default `10`) gates how often a dripstone drips per tick (the Java `doAnimateTick` constant).
- **Dripstone range / count multipliers** — `blockAnimateRangeMultiplier` (1x–4x, default 1x = 16 blocks) and `blockAnimateCountMultiplier` (0–16x, default 1x = 667 samples) mirror the Java `MixinClientLevel` / `MixinLevelRenderer` mixins.
- **Sound category** — `soundCategory` (default `ambient`) applies a per-category volume factor.
- **Vanilla-drip suppression** — the `SoundEngine::play` hook mutes a matching vanilla drip sound when a DripSounds drip was just played nearby, preventing double audio.
- **3D spatialized FMOD audio** — drips are played through the game's bundled `libfmod.so` with 3D positioning at the dripstone block, so they attenuate naturally with distance.
- **In-game Mod Menu V2** — categorized sliders/toggles/dropdowns persisted to `config/config.json`.

## Project layout

- `src/drip/` — platform-independent C++20 drip engine (`Types`, `DripConfig`, `SoundRegistry`, `DripScanner`, `DripEngine`).
- `src/core/` — Android / Bedrock 1.26.62.1 runtime (`Signatures`, `GameBridge`, `FmodAudio`, `Config`, `Runtime`, `Version`, `BedrockAbi`).
- `assets/` — drip sound assets (`sounds.json`, `sounds/{water,lava,water_cauldron,lava_cauldron,driplets,drip}/*.fsb` — the real original-mod FMOD Studio Banks), `lang/`, and the **original DripSounds mod icon**.
- `scripts/` — `package_levipack.py` (packages `libDripSounds.so` + resources into `DripSounds.levipack`).
- `tests/` — host C++20 test suite for the drip engine (no game/FMOD needed).
- `CMakeLists.txt`, `xmake.lua`, `levimod.json`, `.github/workflows/build.yml`.

## Building

### Android (`arm64-v8a`) `.levipack` with CMake + Android NDK

Use **Android NDK r28c (`28.2.13676358`)** — matching LeviLauncher's bundled `libc++_shared.so` (NDK r29/r30 introduce `std::__ndk1::__hash_memory`, which fails to `dlopen` on older runtimes).

```bash
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-android --target DripSounds -j
```

Outputs in `build-android/`:
- `libDripSounds.so`
- `DripSounds.levipack`

Or with `xmake`:
```bash
xmake f -y -p android -a arm64-v8a -m release --ndk=/path/to/android-ndk-r28c
xmake -y
```

### Host engine tests

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Isrc -I/path/to/nlohmann_json/include \
  src/drip/SoundRegistry.cpp src/drip/DripScanner.cpp src/drip/DripEngine.cpp \
  tests/test_drip_engine.cpp -o /tmp/test_drip_engine && /tmp/test_drip_engine
```

Or with CMake:
```bash
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release
cmake --build build-host -j && ctest --test-dir build-host --output-on-failure
```

## Sound assets

By default the mod plays the **bundled real DripSounds audio** — `.fsb` (FMOD Studio Bank) files from
`assets/waterdripsound/sounds/{water,lava,water_cauldron,lava_cauldron,driplets,drip}/`. FSB is a core-API
multi-sample format that FMOD's `FMOD_System_CreateSound` loads directly from the file path, so the existing
FMOD backend plays them with no special handling. There are 39 variants total (15 water, 6 lava, plus cauldron,
driplet, and generic drip banks), selected at random per drip.

To customize the drop sound, replace the `.fsb` files with your own (`.fsb`, `.wav`, `.ogg`, or `.mp3` —
`sounds.json` resolves files by name and tries each extension automatically), or set `useVanillaDripSound`
to fall back to the vanilla dripstone drip sound events.

## Config

Persisted to `config/config.json` (editable in-game via the Mod Menu):

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `enabled` | bool | `true` | Master toggle. |
| `volume` | float 0–1 | `0.3` | Drip sound volume. |
| `dripChance` | int 1–100 | `10` | "One in N" drip probability per dripstone per tick. |
| `useDripstoneSounds` | bool | `true` | Apply vanilla `rand*0.7+0.3` volume randomization. |
| `useVanillaDripSound` | bool | `false` | Play the vanilla dripstone drip sounds instead of the bundled FSB audio. Off (default) = real original-mod audio. |
| `soundCategory` | string | `ambient` | `ambient`, `blocks`, `players`, `master`, `music`, `records`, `voices`. |
| `blockAnimateRangeMultiplier` | float 0.25–4 | `1.0` | Scan radius multiplier (1x = 16 blocks). |
| `blockAnimateCountMultiplier` | float 0–16 | `1.0` | Sample budget multiplier (1x = 667). |

## Credits

- **pieking1215** — Original [DripSounds](https://github.com/qqchoke99-bot/DripSounds-bedrock) Java mod.
- **Sollace** — [Presence Footsteps](https://github.com/Sollace/Presence-Footsteps), whose Bedrock port provided the verified 1.26.62.1 hooking/FMOD/packaging infrastructure reused here.
- **QYCottage** — [BedrockTools](https://github.com/QYCottage/BedrockTools) for the LeviLauncher C++20 SDK & 1.26.6X patterns.
- **LiteLDev** — [LeviLaunchroid](https://github.com/LiteLDev/LeviLaunchroid) and [preloader-android](https://github.com/LiteLDev/preloader-android).

## License

MIT — runtime, hooks, engine, build configuration, packaging scripts, and tests. Sound assets are provided as synthesized placeholders and may be replaced freely.
