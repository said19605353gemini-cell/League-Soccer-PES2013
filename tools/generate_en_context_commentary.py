#!/usr/bin/env python3
"""
Generate context-aware British English commentary clips into data/media/sounds/commentary/en/
without overwriting any existing ISN Patch 26 clips.
"""

from __future__ import annotations

import asyncio
import io
import struct
import wave
from pathlib import Path
from typing import List

import av
import edge_tts

ROOT = Path(r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer")
COMM_EN_DIR = ROOT / "data" / "media" / "sounds" / "commentary" / "en"
SR = 22050


def write_wav_mono(path: Path, samples: List[float], target_peak: float = 0.90) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    peak = max((abs(s) for s in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    scale = target_peak / peak
    raw = bytearray(len(samples) * 2)
    for i, s in enumerate(samples):
        v = int(max(-32767, min(32767, round(s * scale * 32767.0))))
        struct.pack_into("<h", raw, i * 2, v)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(bytes(raw))


async def tts_to_pcm(text: str, voice: str, rate: str, pitch: str = "+0Hz") -> List[float]:
    comm = edge_tts.Communicate(text, voice=voice, rate=rate, pitch=pitch)
    mp3_bytes = bytearray()
    async for chunk in comm.stream():
        if chunk["type"] == "audio":
            mp3_bytes.extend(chunk["data"])
    container = av.open(io.BytesIO(bytes(mp3_bytes)), format="mp3")
    resampler = av.AudioResampler(format="s16", layout="mono", rate=SR)
    out: List[float] = []
    for frame in container.decode(audio=0):
        for rframe in resampler.resample(frame):
            arr = bytes(rframe.planes[0])
            count = len(arr) // 2
            vals = struct.unpack(f"<{count}h", arr)
            out.extend(v / 32768.0 for v in vals)
    container.close()
    thresh = 0.015
    i0 = 0
    while i0 < len(out) and abs(out[i0]) < thresh:
        i0 += 1
    i1 = len(out) - 1
    while i1 > i0 and abs(out[i1]) < thresh:
        i1 -= 1
    pad = int(0.04 * SR)
    return out[max(0, i0 - pad) : min(len(out), i1 + pad)]


async def main_async() -> None:
    en_spiker = "en-GB-RyanNeural"
    en_yorumcu = "en-GB-SoniaNeural"

    clips = {
        "equalizer_01": (en_spiker, "+14%", "+4Hz", "GOOOAL! They are back on level terms! All square again!"),
        "equalizer_02": (en_spiker, "+14%", "+4Hz", "THE EQUALIZER! Right back into this contest!"),
        "go_ahead_01": (en_spiker, "+14%", "+4Hz", "GOOOAL! They have the lead! What a huge moment in this match!"),
        "go_ahead_02": (en_spiker, "+14%", "+4Hz", "IN FRONT! Clinical finish to edge ahead!"),
        "counter_01": (en_spiker, "+12%", "+2Hz", "Bursting forward on the counter-attack! Acres of space ahead!"),
        "counter_02": (en_spiker, "+12%", "+2Hz", "Swift breakaway! They are streaming forward at pace!"),
        "danger_box_01": (en_spiker, "+10%", "+2Hz", "Into the danger area now, defenders scrambling!"),
        "danger_box_02": (en_spiker, "+10%", "+2Hz", "Real danger inside the penalty box!"),
        "long_shot_01": (en_spiker, "+12%", "+4Hz", "Tries his luck from thirty yards! Cracking strike!"),
        "long_shot_02": (en_spiker, "+12%", "+4Hz", "Ambition from long range! Hits it with real venom!"),
        "tackle_02": (en_spiker, "+8%", "+0Hz", "Crunching challenge! Timed that tackle to perfection."),
        "freekick_01": (en_spiker, "+8%", "+0Hz", "Free kick in a very dangerous position right on the edge of the box."),
        "freekick_02": (en_spiker, "+8%", "+0Hz", "Clean opportunity from the set piece here."),
        "late_drama_01": (en_spiker, "+10%", "+2Hz", "Late drama looming as we enter the closing minutes!"),
        "late_drama_02": (en_spiker, "+10%", "+2Hz", "On a knife edge now, one goal could decide everything!"),
        "dominant_01": (en_spiker, "+8%", "+0Hz", "Complete control now, flexing their attacking muscle."),
        "dominant_02": (en_spiker, "+8%", "+0Hz", "Commanding cushion on the scoreboard, playing with total confidence."),
        "midfield_01": (en_spiker, "+4%", "+0Hz", "Tight battle in the middle of the park for possession."),
        "midfield_02": (en_spiker, "+4%", "+0Hz", "Patient build-up across midfield, probing for an opening."),
        "analyst_counter_01": (en_yorumcu, "+8%", "+0Hz", "Lightning transition from defence to attack, caught them completely open!"),
        "analyst_late_01": (en_yorumcu, "+8%", "+0Hz", "Every single touch carries huge weight at this stage of the game!"),
    }

    generated = 0
    for key, (voice, rate, pitch, text) in clips.items():
        dst = COMM_EN_DIR / f"{key}.wav"
        if not dst.exists():
            pcm = await tts_to_pcm(text, voice, rate, pitch)
            write_wav_mono(dst, pcm)
            generated += 1
            print(f"[Audio EN Context] Generated {dst.name}")
    print(f"[Audio EN Context] Done (newly generated: {generated}, total checked: {len(clips)}).")


if __name__ == "__main__":
    asyncio.run(main_async())
