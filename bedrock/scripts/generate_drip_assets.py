#!/usr/bin/env python3
"""Generate placeholder drip sound assets (WAV, PCM 16-bit mono) for the
DripSounds Bedrock port.

These are synthetic but functional drip tones so the mod is immediately
playable out of the box. Replace the files under
assets/waterdripsound/sounds/{water,lava}/ with real drip recordings
(.wav or .ogg) to customize the sound.

- water drip: short sine "plink" with a quick exponential decay and a
  slight downward pitch sweep (a recognizable water droplet).
- lava drip: lower, bubblier tone with added filtered noise (a thick
  lava glob dripping).
"""
import math
import random
import struct
import wave
from pathlib import Path

SR = 44100


def write_wav(path: Path, samples):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        frames = bytearray()
        for s in samples:
            v = max(-1.0, min(1.0, s))
            frames += struct.pack("<h", int(v * 32767))
        w.writeframes(bytes(frames))


def water_drip(seed: int, dur: float = 0.28) -> list[float]:
    rng = random.Random(seed)
    n = int(SR * dur)
    base = rng.uniform(880.0, 1320.0)        # A5..E6 region
    drop = rng.uniform(120.0, 260.0)         # downward pitch sweep
    out = []
    for i in range(n):
        t = i / SR
        prog = i / n
        # exponential decay envelope
        env = math.exp(-9.0 * prog)
        # instant attack so the "plink" is crisp
        if prog < 0.01:
            env *= prog / 0.01
        freq = base - drop * prog
        phase = 2.0 * math.pi * freq * t
        # a touch of 2nd harmonic for body
        sample = math.sin(phase) + 0.25 * math.sin(2.0 * phase)
        # tiny noise burst at the very start for the impact
        if prog < 0.03:
            sample += (rng.uniform(-1.0, 1.0) * 0.15 * (1.0 - prog / 0.03))
        out.append(sample * env * 0.6)
    return out


def lava_drip(seed: int, dur: float = 0.42) -> list[float]:
    rng = random.Random(seed)
    n = int(SR * dur)
    base = rng.uniform(180.0, 320.0)         # low, thick
    drop = rng.uniform(40.0, 120.0)
    out = []
    for i in range(n):
        t = i / SR
        prog = i / n
        env = math.exp(-5.0 * prog)
        if prog < 0.02:
            env *= prog / 0.02
        freq = base - drop * prog
        phase = 2.0 * math.pi * freq * t
        sample = math.sin(phase) + 0.4 * math.sin(2.0 * phase) + 0.15 * math.sin(0.5 * phase)
        # bubbling noise throughout, stronger while the glob is "forming"
        noise = rng.uniform(-1.0, 1.0)
        sample += noise * 0.18 * env
        out.append(sample * env * 0.55)
    return out


def main() -> None:
    root = Path(__file__).resolve().parents[1] / "assets" / "waterdripsound" / "sounds"
    water_dir = root / "water"
    lava_dir = root / "lava"
    for i in range(1, 4):
        write_wav(water_dir / f"drip{i}.wav", water_drip(1000 + i))
        write_wav(lava_dir / f"drip{i}.wav", lava_drip(2000 + i))
    for d in (water_dir, lava_dir):
        for f in sorted(d.glob("*.wav")):
            print(f"{f.relative_to(root.parent.parent)}  {f.stat().st_size} bytes")


if __name__ == "__main__":
    main()
