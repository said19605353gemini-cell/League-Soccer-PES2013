#!/usr/bin/env python3
"""Generate 4 upbeat multi-instrument stadium-pop/dance menu BGM tracks (WAV 22050 Hz PCM16)."""

import math
import os
import random
import shutil
import struct
import wave
from typing import Callable, List, Sequence

SOUNDS_DIR = r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer\data\media\sounds"
SR = 22050


def midi_to_hz(note: int) -> float:
    return 440.0 * (2.0 ** ((note - 69) / 12.0))


def write_wav_mono(path: str, samples: List[float], sr: int = SR):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # Peak normalize to 0.88 for clean punch without clipping
    peak = max((abs(s) for s in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    scale = 0.88 / peak

    # Crossfade very first & last 40 ms slightly so seamless loop has zero click
    xf = min(int(0.04 * sr), len(samples) // 8)
    for i in range(xf):
        t = i / xf
        samples[i] *= t
        samples[-1 - i] *= t

    raw = bytearray(len(samples) * 2)
    for i, s in enumerate(samples):
        v = int(max(-32767, min(32767, round(s * scale * 32767.0))))
        struct.pack_into("<h", raw, i * 2, v)

    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(bytes(raw))


def add_kick(buf: List[float], start_sec: float, amp: float = 0.85, punch: float = 1.0):
    i0 = int(start_sec * SR)
    dur = int(0.24 * SR)
    phase = 0.0
    for k in range(dur):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        freq = (50.0 + 115.0 * punch * math.exp(-t * 36.0))
        phase += 2.0 * math.pi * freq / SR
        env = math.exp(-t * 14.0) * min(1.0, t / 0.002)
        click = math.sin(2.0 * math.pi * 1600.0 * t) * math.exp(-t * 180.0) * 0.25
        buf[idx] += (math.sin(phase) * env + click) * amp


def add_snare_clap(buf: List[float], start_sec: float, amp: float = 0.55, rng: random.Random = None):
    i0 = int(start_sec * SR)
    dur = int(0.18 * SR)
    r = rng or random.Random(42)
    for k in range(dur):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        body = math.sin(2.0 * math.pi * 195.0 * t) * math.exp(-t * 28.0) * 0.45
        clap_burst = (1.0 if (k % 210 < 90 and t < 0.03) else 0.65)
        noise = (r.random() * 2.0 - 1.0) * math.exp(-t * 20.0) * clap_burst
        buf[idx] += (body + noise * 0.85) * amp


def add_hat(buf: List[float], start_sec: float, amp: float = 0.22, open_hat: bool = False, rng: random.Random = None):
    i0 = int(start_sec * SR)
    dur = int((0.14 if open_hat else 0.055) * SR)
    decay = 20.0 if open_hat else 70.0
    r = rng or random.Random(99)
    prev = 0.0
    for k in range(dur):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        n = r.random() * 2.0 - 1.0
        hp = n - prev  # high-pass character
        prev = n
        buf[idx] += hp * math.exp(-t * decay) * amp


def add_bass_note(buf: List[float], start_sec: float, dur_sec: float, midi: int, amp: float = 0.48):
    f = midi_to_hz(midi)
    i0 = int(start_sec * SR)
    n = int(dur_sec * SR)
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        env = min(1.0, t / 0.008) * math.exp(-t * 4.5) * (1.0 - max(0.0, (t - (dur_sec - 0.02)) / 0.02))
        if env <= 0.0:
            continue
        # Warm punchy synth bass (fundamental + 2nd + soft 3rd harmonic)
        val = (math.sin(2.0 * math.pi * f * t) * 0.72 +
               math.sin(2.0 * math.pi * 2.0 * f * t) * 0.24 * math.exp(-t * 8.0) +
               math.sin(2.0 * math.pi * 3.0 * f * t) * 0.10 * math.exp(-t * 14.0))
        buf[idx] += val * env * amp


def add_chord_stab(buf: List[float], start_sec: float, dur_sec: float, notes: Sequence[int],
                   amp: float = 0.22, bright: float = 1.0):
    i0 = int(start_sec * SR)
    n = int(dur_sec * SR)
    freqs = [midi_to_hz(m) for m in notes]
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        att = min(1.0, t / 0.012)
        rel = 1.0 - max(0.0, (t - (dur_sec - 0.04)) / 0.04)
        env = att * rel * math.exp(-t * 2.2)
        if env <= 0.0:
            continue
        s = 0.0
        for f in freqs:
            s += (math.sin(2.0 * math.pi * f * t) * 0.60 +
                  math.sin(2.0 * math.pi * 2.0 * f * t) * 0.26 * bright +
                  math.sin(2.0 * math.pi * 3.0 * f * t) * 0.12 * bright)
        buf[idx] += (s / max(1, len(freqs))) * env * amp


def add_lead_note(buf: List[float], start_sec: float, dur_sec: float, midi: int,
                  amp: float = 0.34, timbre: str = "synth"):
    f = midi_to_hz(midi)
    i0 = int(start_sec * SR)
    n = int(dur_sec * SR)
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        att = min(1.0, t / 0.010)
        rel = max(0.0, min(1.0, (dur_sec - t) / 0.035))
        vib = 1.0 + 0.004 * math.sin(2.0 * math.pi * 5.8 * t) if t > 0.08 else 1.0
        fi = f * vib
        if timbre == "brass":
            # Bright stadium brass/lead synth
            env = att * rel * (0.65 + 0.35 * math.exp(-t * 3.0))
            val = (math.sin(2.0 * math.pi * fi * t) * 0.55 +
                   math.sin(2.0 * math.pi * 2.0 * fi * t) * 0.30 +
                   math.sin(2.0 * math.pi * 3.0 * fi * t) * 0.15 +
                   math.sin(2.0 * math.pi * 4.0 * fi * t) * 0.08)
        elif timbre == "pluck":
            # Latin/guitar pluck
            env = att * rel * math.exp(-t * 5.2)
            val = (math.sin(2.0 * math.pi * fi * t) * 0.62 +
                   math.sin(2.0 * math.pi * 2.0 * fi * t) * 0.28 +
                   math.sin(2.0 * math.pi * 4.0 * fi * t) * 0.10 * math.exp(-t * 12.0))
        else:
            # Euphoric supersaw-ish twin detuned lead
            env = att * rel * (0.72 + 0.28 * math.exp(-t * 2.5))
            val = (0.45 * math.sin(2.0 * math.pi * fi * 0.996 * t) +
                   0.45 * math.sin(2.0 * math.pi * fi * 1.004 * t) +
                   0.25 * math.sin(2.0 * math.pi * 2.0 * fi * t) +
                   0.10 * math.sin(2.0 * math.pi * 3.0 * fi * t))
        buf[idx] += val * env * amp


def render_track(bpm: float, bars: int, chords: List[List[int]], bass_roots: List[int],
                 melody_steps: List[int], timbre: str, drum_style: str) -> List[float]:
    beat_sec = 60.0 / bpm
    bar_sec = 4.0 * beat_sec
    total_sec = bars * bar_sec
    buf = [0.0] * int(total_sec * SR)
    rng = random.Random(int(bpm * 100))

    for bar in range(bars):
        b0 = bar * bar_sec
        chord = chords[bar % len(chords)]
        root = bass_roots[bar % len(bass_roots)]

        # 16th-note grid per bar
        for step in range(16):
            t = b0 + step * (beat_sec * 0.25)
            if drum_style == "four_on_floor":
                if step % 4 == 0:
                    add_kick(buf, t, 0.85)
                if step in (4, 12):
                    add_snare_clap(buf, t, 0.56, rng)
                if step % 2 == 1:
                    add_hat(buf, t, 0.24, open_hat=(step % 4 == 2), rng=rng)
                else:
                    add_hat(buf, t, 0.11, open_hat=False, rng=rng)
                # Driving offbeat octave bass
                if step % 2 == 0:
                    note = root if step % 4 == 0 else root + 12
                    add_bass_note(buf, t, beat_sec * 0.42, note, 0.46)
                # Pump chord stabs on offbeats + 1
                if step in (0, 3, 6, 8, 11, 14):
                    add_chord_stab(buf, t, beat_sec * 0.48, chord, 0.23, bright=1.1)
            elif drum_style == "latin_groove":
                if step in (0, 6, 8, 14):
                    add_kick(buf, t, 0.88, punch=1.1)
                if step in (4, 12, 15):
                    add_snare_clap(buf, t, 0.54 if step != 15 else 0.25, rng)
                add_hat(buf, t, 0.20 if step % 2 == 0 else 0.12, open_hat=(step in (2, 10)), rng=rng)
                if step in (0, 3, 6, 8, 10, 14):
                    note = root if step in (0, 8) else (root + 7 if step == 10 else root + 12)
                    add_bass_note(buf, t, beat_sec * 0.45, note, 0.48)
                if step in (2, 6, 10, 14):
                    add_chord_stab(buf, t, beat_sec * 0.42, chord, 0.25, bright=1.0)
            else:
                # Indie rock / upbeat stadium anthem
                if step in (0, 4, 8, 10, 12):
                    add_kick(buf, t, 0.84)
                if step in (4, 12):
                    add_snare_clap(buf, t, 0.58, rng)
                if step % 2 == 0:
                    add_hat(buf, t, 0.20, open_hat=(step == 14), rng=rng)
                if step % 2 == 0:
                    add_bass_note(buf, t, beat_sec * 0.45, root + (12 if step == 6 or step == 14 else 0), 0.46)
                if step in (0, 2, 4, 6, 8, 10, 12, 14):
                    add_chord_stab(buf, t, beat_sec * 0.44, chord, 0.20, bright=1.2)

        # Catchy 2-bar lead hook
        bar_in_phrase = bar % 2
        phrase_steps = melody_steps[bar_in_phrase * 8 : (bar_in_phrase + 1) * 8]
        for s8, midi in enumerate(phrase_steps):
            if midi > 0:
                t = b0 + s8 * (beat_sec * 0.5)
                dur = beat_sec * (0.85 if (s8 + 1 < 8 and phrase_steps[s8 + 1] == 0) else 0.44)
                add_lead_note(buf, t, dur, midi, amp=0.35, timbre=timbre)
                # Subtle octave sparkle on climax bars (bars 4..11)
                if bar >= 4:
                    add_lead_note(buf, t, dur, midi + 12, amp=0.11, timbre="synth")

    return buf


def main():
    # Track 1: Rio Stadium Groove (118 BPM, 12 bars ~ 24.4s) - Latin pop stadium vibe
    t1 = render_track(
        bpm=118.0,
        bars=12,
        chords=[[60, 64, 67, 71], [57, 60, 64, 69], [53, 57, 60, 65], [55, 59, 62, 67]],  # Cmaj7 - Am - F - G
        bass_roots=[36, 33, 29, 31],
        melody_steps=[
            72, 76, 79, 0, 76, 74, 72, 0,
            69, 72, 76, 0, 74, 72, 71, 67,
        ],
        timbre="brass",
        drum_style="latin_groove",
    )
    p1 = os.path.join(SOUNDS_DIR, "menu_track_1.wav")
    write_wav_mono(p1, t1)

    # Track 2: Champions Lights (126 BPM, 12 bars ~ 22.8s) - Euro-dance stadium pop
    t2 = render_track(
        bpm=126.0,
        bars=12,
        chords=[[62, 65, 69], [58, 62, 65], [60, 64, 67], [57, 60, 64]],  # Dm - Bb - C - Am
        bass_roots=[38, 34, 36, 33],
        melody_steps=[
            74, 0, 77, 81, 0, 79, 77, 74,
            76, 0, 79, 81, 0, 76, 74, 72,
        ],
        timbre="synth",
        drum_style="four_on_floor",
    )
    p2 = os.path.join(SOUNDS_DIR, "menu_track_2.wav")
    write_wav_mono(p2, t2)

    # Track 3: Arena Anthem (130 BPM, 14 bars ~ 25.8s) - Upbeat PES 13 Indie Pop/Rock
    t3 = render_track(
        bpm=130.0,
        bars=14,
        chords=[[64, 68, 71], [61, 64, 68], [57, 61, 64], [59, 63, 66]],  # E - C#m - A - B
        bass_roots=[40, 37, 33, 35],
        melody_steps=[
            76, 76, 79, 80, 0, 78, 76, 75,
            76, 0, 83, 80, 78, 0, 76, 0,
        ],
        timbre="pluck",
        drum_style="indie",
    )
    p3 = os.path.join(SOUNDS_DIR, "menu_track_3.wav")
    write_wav_mono(p3, t3)

    # Track 4: Istanbul Derby Pulse (122 BPM, 12 bars ~ 23.6s) - Catchy club/dance groove
    t4 = render_track(
        bpm=122.0,
        bars=12,
        chords=[[61, 64, 68], [59, 63, 66], [57, 61, 64], [56, 60, 63]],  # C#m - B - A - G#
        bass_roots=[37, 35, 33, 32],
        melody_steps=[
            73, 76, 77, 80, 0, 79, 77, 76,
            75, 76, 79, 77, 76, 73, 72, 0,
        ],
        timbre="brass",
        drum_style="four_on_floor",
    )
    p4 = os.path.join(SOUNDS_DIR, "menu_track_4.wav")
    write_wav_mono(p4, t4)

    shutil.copyfile(p1, os.path.join(SOUNDS_DIR, "menu_bgm.wav"))
    print("Generated 4 popular upbeat BGM tracks + menu_bgm.wav fallback.")


if __name__ == "__main__":
    main()
