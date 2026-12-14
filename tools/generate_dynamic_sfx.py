#!/usr/bin/env python3
"""Generate crisp 16-bit PCM mono 44.1 kHz dynamic stadium/match SFX WAVs."""

from __future__ import annotations

import math
import os
import random
import struct
import wave
from pathlib import Path

SAMPLE_RATE = 44100
OUT_DIR = Path(__file__).resolve().parents[1] / "data" / "media" / "sounds"


def write_wav(path: Path, samples: list[float]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    peak = max((abs(s) for s in samples), default=1.0)
    scale = 30000.0 / max(peak, 1e-5)
    frames = bytearray()
    for s in samples:
        v = int(max(-32767, min(32767, round(s * scale))))
        frames += struct.pack("<h", v)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        w.writeframes(bytes(frames))


def gen_goalpost_clang() -> list[float]:
    dur = 0.68
    n = int(SAMPLE_RATE * dur)
    out = []
    # Metallic tubular post modes
    modes = [(312.0, 1.0, 7.5), (685.0, 0.78, 9.0), (1140.0, 0.55, 11.5), (1790.0, 0.35, 15.0)]
    for i in range(n):
        t = i / SAMPLE_RATE
        attack = min(1.0, t / 0.0025)
        val = 0.0
        for freq, amp, decay in modes:
            val += amp * math.sin(2.0 * math.pi * freq * t) * math.exp(-decay * t)
        if t < 0.025:
            val += (random.random() * 2.0 - 1.0) * 0.45 * math.exp(-90.0 * t)
        out.append(val * attack)
    return out


def gen_net_swish() -> list[float]:
    dur = 0.42
    n = int(SAMPLE_RATE * dur)
    out = []
    lp = 0.0
    for i in range(n):
        t = i / SAMPLE_RATE
        env = math.sin(min(1.0, t / 0.06) * math.pi * 0.5) * math.exp(-8.5 * max(0.0, t - 0.04))
        white = random.random() * 2.0 - 1.0
        lp = lp * 0.72 + white * 0.28
        hp = white - lp * 0.65
        rope = 0.25 * math.sin(2.0 * math.pi * 165.0 * t) * math.exp(-16.0 * t)
        out.append((hp * 0.8 + rope) * env)
    return out


def gen_whistle_blow() -> list[float]:
    dur = 0.55
    n = int(SAMPLE_RATE * dur)
    out = []
    for i in range(n):
        t = i / SAMPLE_RATE
        env = min(1.0, t / 0.015) * (1.0 if t < 0.42 else max(0.0, 1.0 - (t - 0.42) / 0.13))
        pea = 0.65 + 0.35 * math.sin(2.0 * math.pi * 38.0 * t)
        f1 = 2850.0 + 45.0 * math.sin(2.0 * math.pi * 38.0 * t)
        f2 = 3010.0 - 35.0 * math.sin(2.0 * math.pi * 38.0 * t)
        tone = 0.6 * math.sin(2.0 * math.pi * f1 * t) + 0.5 * math.sin(2.0 * math.pi * f2 * t)
        air = (random.random() * 2.0 - 1.0) * 0.14
        out.append((tone * pea + air) * env)
    return out


def gen_kick_power() -> list[float]:
    dur = 0.24
    n = int(SAMPLE_RATE * dur)
    out = []
    for i in range(n):
        t = i / SAMPLE_RATE
        env = math.exp(-22.0 * t)
        thump_f = 135.0 * math.exp(-18.0 * t) + 48.0
        thump = math.sin(2.0 * math.pi * thump_f * t) * env
        snap = (random.random() * 2.0 - 1.0) * 0.42 * math.exp(-55.0 * t)
        out.append(thump + snap)
    return out


def main() -> None:
    random.seed(2027)
    specs = {
        "goalpost_clang.wav": gen_goalpost_clang(),
        "net_swish.wav": gen_net_swish(),
        "whistle_blow.wav": gen_whistle_blow(),
        "kick_power.wav": gen_kick_power(),
    }
    for name, samples in specs.items():
        p = OUT_DIR / name
        write_wav(p, samples)
        print(f"Wrote {p} ({len(samples)} samples)")


if __name__ == "__main__":
    main()

