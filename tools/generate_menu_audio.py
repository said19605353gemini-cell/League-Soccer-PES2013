#!/usr/bin/env python3
"""
Generate authentic PES 2013 style Menu UI Audio:
1. data/media/sounds/menu_bgm.wav - 24s seamless energetic broadcast menu theme (synths + bass + groove)
2. data/media/sounds/hover.wav    - crisp metallic futuristic UI navigation swoosh/tick
3. data/media/sounds/click.wav    - sleek PES glass confirm chime
"""

import math
import os
import random
import struct
import wave

SR = 22050
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
SOUNDS_DIR = os.path.join(REPO_ROOT, "data", "media", "sounds")


def save_wav(path: str, samples: list[float], peak_level: float = 28000.0) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max((abs(x) for x in samples), default=1.0)
    scale = peak_level / max(peak, 0.01)
    pcm = struct.pack(
        f"<{len(samples)}h",
        *[max(-32767, min(32767, int(x * scale))) for x in samples],
    )
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm)


def midi_to_hz(m: float) -> float:
    return 440.0 * (2.0 ** ((m - 69.0) / 12.0))


def build_hover_sfx() -> None:
    dur = 0.095
    n = int(dur * SR)
    buf = []
    phase = 0.0
    for k in range(n):
        t = k / SR
        # Sleek metallic upward blip (1050Hz -> 1650Hz) with fast decay
        f = 1050.0 + 600.0 * (t / dur)
        phase += 2.0 * math.pi * f / SR
        env = min(1.0, k / max(1, int(0.004 * SR))) * math.exp(-t * 36.0)
        s = env * (0.68 * math.sin(phase) + 0.25 * math.sin(2.0 * phase))
        buf.append(s)
    save_wav(os.path.join(SOUNDS_DIR, "hover.wav"), buf, peak_level=22000.0)


def build_click_sfx() -> None:
    dur = 0.22
    n = int(dur * SR)
    buf = []
    p1 = 0.0
    p2 = 0.0
    for k in range(n):
        t = k / SR
        # PES style crisp dual-tone glass confirm chime (C6 -> E6 / G6 harmonic)
        f1 = 1046.5 if t < 0.045 else 1567.98
        f2 = 1318.51
        p1 += 2.0 * math.pi * f1 / SR
        p2 += 2.0 * math.pi * f2 / SR
        env = min(1.0, k / max(1, int(0.004 * SR))) * math.exp(-t * 16.5)
        s = env * (0.62 * math.sin(p1) + 0.35 * math.sin(p2) + 0.12 * math.sin(2.0 * p1))
        buf.append(s)
    save_wav(os.path.join(SOUNDS_DIR, "click.wav"), buf, peak_level=26000.0)


def build_menu_bgm() -> None:
    # 120 BPM -> 2.0s per bar -> 12 bars = 24.0s exact loop
    dur = 24.0
    n = int(dur * SR)
    buf = [0.0] * n
    rng = random.Random(2013)

    # Chord progression: Am9 -> Fmaj7 -> C -> G (repeated 3x across 24s cleanly)
    chords = [
        (0.0, 2.0, [57, 60, 64, 67, 71], 45),
        (2.0, 2.0, [53, 57, 60, 64], 41),
        (4.0, 2.0, [60, 64, 67, 72], 48),
        (6.0, 2.0, [55, 59, 62, 67], 43),
    ]

    for rep in range(3):
        bar_off = rep * 8.0
        for t0, cdur, notes, bass in chords:
            st = bar_off + t0
            i0 = int(st * SR)
            cn = int(cdur * SR)
            # Warm analog pad chord
            for midi in notes:
                f = midi_to_hz(midi)
                for k in range(cn):
                    idx = i0 + k
                    if idx >= n:
                        break
                    tk = k / SR
                    env = min(1.0, tk / 0.14) * min(1.0, (cdur - tk) / 0.14)
                    buf[idx] += 0.075 * env * (
                        math.sin(2.0 * math.pi * f * tk)
                        + 0.35 * math.sin(2.0 * math.pi * (f * 1.003) * tk)
                    )
            # Grooving synced eighth-note synth bassline
            step = 0.25
            for s in range(8):
                b0 = int((st + s * step) * SR)
                bf = midi_to_hz(bass + (12 if s in (3, 6) else 0))
                bn = int(0.21 * SR)
                for k in range(bn):
                    idx = b0 + k
                    if idx >= n:
                        break
                    tk = k / SR
                    env = min(1.0, tk / 0.01) * math.exp(-tk * 8.5)
                    buf[idx] += 0.22 * env * (
                        0.7 * math.sin(2.0 * math.pi * bf * tk)
                        + 0.3 * math.sin(4.0 * math.pi * bf * tk)
                    )

        # Upbeat bright plucky lead melody
        lead = [
            (0.0, 0.45, 76), (0.5, 0.45, 79), (1.0, 0.70, 81), (1.75, 0.25, 79),
            (2.0, 0.45, 76), (2.5, 0.45, 74), (3.0, 0.90, 72),
            (4.0, 0.45, 76), (4.5, 0.45, 79), (5.0, 0.70, 84), (5.75, 0.25, 83),
            (6.0, 0.45, 81), (6.5, 0.45, 79), (7.0, 0.90, 79),
        ]
        for lt, ld, lm in lead:
            if rep == 0 and lt < 4.0:
                continue  # Smooth intro build-up
            li0 = int((bar_off + lt) * SR)
            ln = int(ld * SR)
            lf = midi_to_hz(lm)
            for k in range(ln):
                idx = li0 + k
                if idx >= n:
                    break
                tk = k / SR
                env = min(1.0, tk / 0.015) * math.exp(-tk * 4.2)
                buf[idx] += 0.14 * env * (
                    0.7 * math.sin(2.0 * math.pi * lf * tk)
                    + 0.25 * math.sin(2.0 * math.pi * lf * 2.0 * tk)
                )

    # Four-on-the-floor electronic pop kick + crisp hi-hat groove (120 BPM)
    t = 0.0
    beat = 0
    while t < dur - 0.15:
        i0 = int(t * SR)
        # Kick on every quarter note (0.5s)
        ph = 0.0
        for k in range(int(0.18 * SR)):
            if i0 + k >= n:
                break
            tk = k / SR
            f = 120.0 * math.exp(-tk * 22.0) + 48.0
            ph += 2.0 * math.pi * f / SR
            buf[i0 + k] += 0.26 * math.exp(-tk * 13.0) * math.sin(ph)
        # Snare / clap on beats 1, 3
        if beat % 2 == 1:
            for k in range(int(0.11 * SR)):
                if i0 + k >= n:
                    break
                tk = k / SR
                buf[i0 + k] += 0.12 * math.exp(-tk * 25.0) * rng.uniform(-1.0, 1.0)
        # Crisp off-beat hi-hat
        hi0 = int((t + 0.25) * SR)
        for k in range(int(0.045 * SR)):
            if hi0 + k >= n:
                break
            tk = k / SR
            buf[hi0 + k] += 0.07 * math.exp(-tk * 55.0) * rng.uniform(-1.0, 1.0)
        t += 0.5
        beat += 1

    # Gentle stereo-feeling hall echo + seamless loop boundary fade
    d1 = int(0.1875 * SR)  # dotted 8th delay
    out = buf[:]
    for i in range(n):
        if i >= d1:
            out[i] += 0.22 * buf[i - d1]
    fade = int(0.08 * SR)
    for k in range(fade):
        w = k / fade
        out[k] *= w
        out[n - 1 - k] *= w
    save_wav(os.path.join(SOUNDS_DIR, "menu_bgm.wav"), out, peak_level=24500.0)


def main() -> None:
    build_hover_sfx()
    build_click_sfx()
    build_menu_bgm()
    print("Generated PES 2013 Menu BGM (menu_bgm.wav) + hover.wav + click.wav!")


if __name__ == "__main__":
    main()
