#!/usr/bin/env python3
"""
Upgrade League-Soccer audio assets:
1. Two-Commentator (Spiker + Yorumcu) TR/EN voice clips + updated star player name callouts.
2. Pure crowd-chant & stadium-drum .mp3 files (zero melodic BGM during normal gameplay).
3. Celebratory club goal-music .mp3 fanfares under data/media/sounds/goal_music/.
"""

from __future__ import annotations

import asyncio
import io
import math
import os
import random
import sqlite3
import struct
import wave
from pathlib import Path
from typing import List, Tuple

import av
import edge_tts

ROOT = Path(r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer")
DB_PATH = ROOT / "data" / "databases" / "default" / "database.sqlite"
SOUNDS_DIR = ROOT / "data" / "media" / "sounds"
COMM_TR_DIR = SOUNDS_DIR / "commentary" / "tr"
COMM_EN_DIR = SOUNDS_DIR / "commentary" / "en"
CHANTS_DIR = SOUNDS_DIR / "chants"
GOAL_DIR = SOUNDS_DIR / "goal_music"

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


def write_mp3_mono(path: Path, samples: List[float], target_peak: float = 0.92,
                   rate: int = 44100) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    peak = max((abs(s) for s in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    scale = target_peak / peak

    # Resample SR -> 44100 linearly for standard MP3 encoder compatibility
    ratio = SR / float(rate)
    out_len = int(len(samples) / ratio)
    pcm = bytearray(out_len * 2)
    for i in range(out_len):
        pos = i * ratio
        idx = int(pos)
        frac = pos - idx
        s0 = samples[idx] if idx < len(samples) else 0.0
        s1 = samples[idx + 1] if (idx + 1) < len(samples) else s0
        val = (s0 * (1.0 - frac) + s1 * frac) * scale
        iv = int(max(-32767, min(32767, round(val * 32767.0))))
        struct.pack_into("<h", pcm, i * 2, iv)

    container = av.open(str(path), mode="w", format="mp3")
    stream = container.add_stream("libmp3lame", rate=rate, layout="mono")
    stream.bit_rate = 128000

    chunk_samples = 1152
    for off in range(0, out_len, chunk_samples):
        n = min(chunk_samples, out_len - off)
        frame = av.AudioFrame(format="s16", layout="mono", samples=n)
        frame.sample_rate = rate
        frame.planes[0].update(pcm[off * 2 : (off + n) * 2])
        for packet in stream.encode(frame):
            container.mux(packet)
    for packet in stream.encode(None):
        container.mux(packet)
    container.close()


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


def build_crowd_drum_chant(duration_sec: float, bpm: float, shouts: List[List[float]]) -> List[float]:
    """Pure rhythmic stadium bass-drum + handclaps + layered supporter chants (NO musical melody)."""
    n = int(duration_sec * SR)
    buf = [0.0] * n
    rng = random.Random(int(bpm * 100) + 17)

    # Filtered crowd noise bed
    lp1, lp2 = 0.0, 0.0
    for i in range(n):
        w = rng.random() * 2.0 - 1.0
        lp1 = lp1 * 0.91 + w * 0.09
        lp2 = lp2 * 0.97 + w * 0.03
        mod = 0.80 + 0.20 * math.sin(2.0 * math.pi * 0.40 * (i / SR))
        buf[i] += (lp1 * 0.16 + lp2 * 0.18) * mod

    # Stadium bass-drum + clap rhythm
    beat = 60.0 / bpm
    t_drum = 0.0
    step = 0
    while t_drum < duration_sec - 0.15:
        i0 = int(t_drum * SR)
        if step % 4 in (0, 1, 2):
            dur_k = int(0.20 * SR)
            for k in range(min(dur_k, n - i0)):
                tk = k / SR
                f = 92.0 * math.exp(-tk * 16.0) + 40.0
                env = math.exp(-tk * 14.0)
                buf[i0 + k] += math.sin(2.0 * math.pi * f * tk) * env * 0.34
        else:
            dur_c = int(0.09 * SR)
            c_lp = 0.0
            for k in range(min(dur_c, n - i0)):
                tk = k / SR
                c_lp = c_lp * 0.68 + (rng.random() * 2.0 - 1.0) * 0.32
                buf[i0 + k] += c_lp * math.exp(-tk * 34.0) * 0.28
        t_drum += beat * 0.5
        step += 1

    # Layer crowd chant vocals across multiple slightly detuned voices
    t_chant = 0.35
    c_idx = 0
    while t_chant < duration_sec - 1.4 and shouts:
        clip = shouts[c_idx % len(shouts)]
        base_i = int(t_chant * SR)
        for rep in range(5):
            jitter_off = int(rng.uniform(-0.04, 0.05) * SR)
            stretch = rng.uniform(0.95, 1.05)
            amp = rng.uniform(0.14, 0.22)
            for j in range(int(len(clip) / stretch)):
                dst = base_i + jitter_off + j
                if 0 <= dst < n:
                    src = int(j * stretch)
                    if src < len(clip):
                        buf[dst] += clip[src] * amp
        t_chant += max(2.2, len(clip) / SR + 0.55)
        c_idx += 1

    fade = int(0.35 * SR)
    for i in range(fade):
        w = i / float(fade)
        buf[i] *= w
        buf[n - 1 - i] *= w
    return buf


def build_goal_fanfare_mp3(duration_sec: float, root_midi: int, pattern: List[Tuple[int, float, float]],
                          roar_clip: List[float] | None = None) -> List[float]:
    """Energetic stadium brass + kick drum + crowd roar celebration music (.mp3)."""
    n = int(duration_sec * SR)
    buf = [0.0] * n
    rng = random.Random(root_midi * 313)

    # Crowd eruption bed
    lp = 0.0
    for i in range(n):
        t = i / SR
        lp = lp * 0.90 + (rng.random() * 2.0 - 1.0) * 0.10
        env = min(1.0, t * 4.0) * (1.0 - max(0.0, (t - duration_sec + 1.0)))
        buf[i] += lp * 0.24 * env

    # Driving celebration pulse
    step = 0.24
    t = 0.0
    while t < duration_sec - 0.1:
        i0 = int(t * SR)
        for k in range(min(int(0.18 * SR), n - i0)):
            tk = k / SR
            buf[i0 + k] += math.sin(2.0 * math.pi * (88.0 * math.exp(-tk * 15.0) + 42.0) * tk) * math.exp(-tk * 12.0) * 0.30
        t += step

    # Bright stadium horn chord progression
    for semi, start_s, dur_s in pattern:
        freq = 440.0 * (2.0 ** ((root_midi + semi - 69) / 12.0))
        i0 = int(start_s * SR)
        i1 = min(n, int((start_s + dur_s) * SR))
        for i in range(i0, i1):
            tl = (i - i0) / SR
            env = min(1.0, tl / 0.03) * math.exp(-tl * 2.1)
            sig = (0.55 * math.sin(2.0 * math.pi * freq * tl) +
                   0.30 * math.sin(2.0 * math.pi * freq * 1.5 * tl) +
                   0.22 * math.sin(2.0 * math.pi * freq * 2.0 * tl))
            buf[i] += sig * env * 0.26

    if roar_clip:
        start_r = int(0.15 * SR)
        for j, val in enumerate(roar_clip):
            if start_r + j < n:
                buf[start_r + j] += val * 0.36
    return buf


async def main_async() -> None:
    tr_spiker = "tr-TR-AhmetNeural"
    tr_yorumcu = "tr-TR-EmelNeural"
    en_spiker = "en-GB-RyanNeural"
    en_yorumcu = "en-GB-SoniaNeural"

    # 1. Two-commentator TR & EN clips
    tr_duo_lines = {
        "analyst_goal_01": (tr_yorumcu, "+10%", "+2Hz", "İnanılmaz bir vuruş! Kalecinin uzanabileceği hiçbir nokta yoktu!"),
        "analyst_goal_02": (tr_yorumcu, "+8%", "+0Hz", "Mükemmel bitiricilik! Hücum organizasyonu ders niteliğindeydi."),
        "analyst_goal_03": (tr_yorumcu, "+10%", "+2Hz", "Tam doksana gönderdi! Tribünler ayağa kalktı!"),
        "analyst_save_01": (tr_yorumcu, "+10%", "+2Hz", "Kaleciden altın değerinde refleks kurtarışı, gole izin vermedi!"),
        "analyst_save_02": (tr_yorumcu, "+8%", "+0Hz", "Müthiş uzandı ve topu kornere tokatladı, kalitesini konuşturdu."),
        "analyst_post_01": (tr_yorumcu, "+12%", "+4Hz", "Direkten dönen top! Kalp atışları hızlandı, golle burun buruna!"),
        "analyst_post_02": (tr_yorumcu, "+10%", "+2Hz", "Santimlerle kaçtı, direk adeta çınladı!"),
        "analyst_miss_01": (tr_yorumcu, "+8%", "+0Hz", "Çok yaklaştı ama çerçeveyi kıl payı kaçırdı."),
        "analyst_miss_02": (tr_yorumcu, "+8%", "+0Hz", "Pozisyon çok netti, bir anlık tereddüt golü engelledi."),
        "analyst_card_01": (tr_yorumcu, "+6%", "-2Hz", "Hakem hiç tereddüt etmedi, bu müdahalenin karşılığı kesinlikle kart."),
        "analyst_card_02": (tr_yorumcu, "+6%", "-2Hz", "Oyunun tansiyonu yükseliyor, bu kart dengeleri etkileyebilir."),
        "analyst_banter_01": (tr_yorumcu, "+4%", "+0Hz", "İki takım da orta sahayı hızlı geçiyor, seyir zevki yüksek bir maç izliyoruz."),
        "analyst_banter_02": (tr_yorumcu, "+4%", "+0Hz", "Kanatları iyi kullanan taraf ceza sahasında ciddi tehlike yaratıyor."),
        "analyst_banter_03": (tr_yorumcu, "+4%", "+0Hz", "Savunma arkasına atılan ara paslar her an gol getirebilir."),
        "analyst_banter_04": (tr_yorumcu, "+4%", "+0Hz", "Tribünlerin müthiş desteği sahadaki tempoyu yukarı çekiyor."),
        "goal_03": (tr_spiker, "+16%", "+6Hz", "GOOOOOL! Müthiş bir füze! Top ağlarla buluştu!"),
        "good_shot_04": (tr_spiker, "+12%", "+4Hz", "Uzaktan sert bir şut!"),
        "good_shot_05": (tr_spiker, "+12%", "+4Hz", "Gelişine harika vurdu!"),
        "ambient_04": (tr_spiker, "+4%", "+0Hz", "Ceza sahasına doğru kalabalık hücum hazırlığı."),
        "ambient_05": (tr_spiker, "+4%", "+0Hz", "Orta alanda kıran kırana bir ikili mücadele!"),
        "ambient_06": (tr_spiker, "+4%", "+0Hz", "Tempoyu yükseltiyorlar, taraftar ayakta!"),
    }
    en_duo_lines = {
        "analyst_goal_01": (en_yorumcu, "+8%", "+0Hz", "Unstoppable strike! Right into the top corner, the keeper stood no chance!"),
        "analyst_goal_02": (en_yorumcu, "+8%", "+0Hz", "Clinical finish! Everything about that build-up was pure quality."),
        "analyst_goal_03": (en_yorumcu, "+8%", "+0Hz", "What a rocket! You could hear the net ripple from here!"),
        "analyst_save_01": (en_yorumcu, "+8%", "+0Hz", "World-class reflexes from the goalkeeper! That looked certain to go in."),
        "analyst_save_02": (en_yorumcu, "+8%", "+0Hz", "Strong wrist on the parry! Great athleticism to push it clear."),
        "analyst_post_01": (en_yorumcu, "+10%", "+2Hz", "Off the woodwork! Inches away from a sensational goal!"),
        "analyst_post_02": (en_yorumcu, "+8%", "+0Hz", "So close! The frame of the goal comes to the rescue!"),
        "analyst_miss_01": (en_yorumcu, "+6%", "+0Hz", "Just over the bar! He caught that slightly too well."),
        "analyst_miss_02": (en_yorumcu, "+6%", "+0Hz", "A golden chance goes begging right in front of goal."),
        "analyst_card_01": (en_yorumcu, "+4%", "-2Hz", "No complaints there, the referee had to reach for the pocket."),
        "analyst_card_02": (en_yorumcu, "+4%", "-2Hz", "He will have to walk a tightrope for the rest of this match."),
        "analyst_banter_01": (en_yorumcu, "+4%", "+0Hz", "Both sides are committing numbers into the box, this is wide open."),
        "analyst_banter_02": (en_yorumcu, "+4%", "+0Hz", "Those runs in behind the centre-backs are causing real trouble."),
        "analyst_banter_03": (en_yorumcu, "+4%", "+0Hz", "Brilliant atmosphere inside the ground tonight."),
        "analyst_banter_04": (en_yorumcu, "+4%", "+0Hz", "The pace of this match is relentless!"),
        "goal_03": (en_spiker, "+14%", "+4Hz", "GOOOAL! What a thunderbolt into the net!"),
        "good_shot_04": (en_spiker, "+10%", "+2Hz", "Fired in from distance!"),
        "good_shot_05": (en_spiker, "+10%", "+2Hz", "Struck cleanly on the volley!"),
        "ambient_04": (en_spiker, "+4%", "+0Hz", "Teammates flooding into the penalty area."),
        "ambient_05": (en_spiker, "+4%", "+0Hz", "Shoulder to shoulder battle in midfield!"),
        "ambient_06": (en_spiker, "+4%", "+0Hz", "End to end football right now!"),
    }

    print("[Audio] Generating Two-Commentator TR/EN voice lines...")
    for key, (voice, rate, pitch, text) in tr_duo_lines.items():
        p = COMM_TR_DIR / f"{key}.wav"
        if not p.exists():
            pcm = await tts_to_pcm(text, voice, rate, pitch)
            write_wav_mono(p, pcm)
    for key, (voice, rate, pitch, text) in en_duo_lines.items():
        p = COMM_EN_DIR / f"{key}.wav"
        if not p.exists():
            pcm = await tts_to_pcm(text, voice, rate, pitch)
            write_wav_mono(p, pcm)

    # 2. Updated Star Player Name & Goal callouts for Süper Lig + European clubs (missing ones)
    if DB_PATH.exists():
        con = sqlite3.connect(str(DB_PATH))
        cur = con.cursor()
        # Generate callouts for top players in top Turkish clubs & major European clubs (teams <= 45)
        rows = cur.execute(
            "SELECT id, firstname, lastname FROM players "
            "WHERE team_id IN (2,3,4,5,6,8,9,10,11,13,14,15,16,17,18,19,20,21,22,23,24,25,36,37) "
            "AND formationorder BETWEEN 0 AND 10 AND base_stat >= 0.74 "
            "ORDER BY base_stat DESC LIMIT 120"
        ).fetchall()
        con.close()
        print(f"[Audio] Checking player voice callouts for {len(rows)} star players...")
        for pid, fn, ln in rows:
            name_full = f"{fn} {ln}".strip()
            last = (ln or fn).strip()
            p_tr = COMM_TR_DIR / "players" / f"p_{pid}.wav"
            pg_tr = COMM_TR_DIR / "players_goal" / f"p_{pid}_goal.wav"
            p_en = COMM_EN_DIR / "players" / f"p_{pid}.wav"
            pg_en = COMM_EN_DIR / "players_goal" / f"p_{pid}_goal.wav"
            if not p_tr.exists():
                write_wav_mono(p_tr, await tts_to_pcm(f"{name_full}!", tr_spiker, "+8%", "+0Hz"))
            if not pg_tr.exists():
                write_wav_mono(pg_tr, await tts_to_pcm(f"GOOOOOL! {last}! {name_full} ağları sarstı!", tr_spiker, "+16%", "+6Hz"))
            if not p_en.exists():
                write_wav_mono(p_en, await tts_to_pcm(f"{name_full}!", en_spiker, "+8%", "+0Hz"))
            if not pg_en.exists():
                write_wav_mono(pg_en, await tts_to_pcm(f"GOOOAL! {last}! Brilliant finish by {name_full}!", en_spiker, "+14%", "+4Hz"))

    # 3. Pure crowd + drum stadium chants as .mp3 (NO melodic music notes during match!)
    print("[Audio] Synthesizing pure crowd-chant .mp3 loops (removing melodic gameplay music)...")
    chant_specs = {
        "fb_chant_1.mp3": (118.0, ["Haydi Fener!", "Sarı Lacivert!", "Şampiyon Fener!"]),
        "fb_chant_2.mp3": (122.0, ["Bastır Fener!", "Gol geliyor!"]),
        "fb_chant_3.mp3": (114.0, ["Fenerbahçe!", "Haydi Fener!"]),
        "gs_chant_1.mp3": (120.0, ["Haydi Cimbom!", "Sarı Kırmızı!", "Şampiyon Aslan!"]),
        "gs_chant_2.mp3": (124.0, ["Bastır Galatasaray!", "Cimbombom!"]),
        "gs_chant_3.mp3": (116.0, ["Galatasaray!", "Gol Cimbom!"]),
        "bjk_chant_1.mp3": (122.0, ["Haydi Kartal!", "Siyah Beyaz!", "Şampiyon Beşiktaş!"]),
        "bjk_chant_2.mp3": (118.0, ["Beşiktaş!", "Kartal bastır!"]),
        "bjk_chant_3.mp3": (124.0, ["Siyah Beyaz!", "Haydi Beşiktaş!"]),
        "ts_chant_1.mp3": (120.0, ["Bordo Mavi!", "Haydi Trabzon!", "Fırtına!"]),
        "ts_chant_2.mp3": (116.0, ["Trabzonspor!", "Bastır Fırtına!"]),
        "ts_chant_3.mp3": (122.0, ["Bordo Mavi!", "Haydi Trabzon!"]),
        "chant_drums.mp3": (118.0, ["Oooooh!", "Haydi!", "Şampiyon!"]),
        "chant_ole.mp3": (124.0, ["Ole ole ole!", "Ole ole!"]),
        "chant_anthem.mp3": (116.0, ["Haydi takım!", "Gol gol gol!"]),
    }
    for old_wav in CHANTS_DIR.glob("*.wav"):
        old_wav.unlink(missing_ok=True)
    for fname, (bpm, lines) in chant_specs.items():
        shout_pcms = [await tts_to_pcm(ln, tr_spiker, "+10%", "+2Hz") for ln in lines]
        pcm = build_crowd_drum_chant(10.0, bpm, shout_pcms)
        write_mp3_mono(CHANTS_DIR / fname, pcm)

    # 4. Club Goal Music .mp3 celebrations (ONLY play when a goal is scored)
    print("[Audio] Generating goal celebration fanfare .mp3 files...")
    goal_roar_tr = await tts_to_pcm("Gol! Gol! Gol! Şampiyon!", tr_spiker, "+14%", "+6Hz")
    goal_roar_en = await tts_to_pcm("Goal! What a strike!", en_spiker, "+12%", "+4Hz")
    goal_specs = {
        "goal_fenerbahce.mp3": (62, [(0, 0.0, 0.45), (4, 0.28, 0.45), (7, 0.56, 0.70), (12, 1.05, 1.10), (7, 1.85, 0.45), (12, 2.25, 1.40)], goal_roar_tr),
        "goal_galatasaray.mp3": (64, [(0, 0.0, 0.45), (3, 0.25, 0.45), (7, 0.52, 0.65), (10, 0.95, 0.55), (12, 1.45, 1.45), (7, 2.40, 1.20)], goal_roar_tr),
        "goal_besiktas.mp3": (60, [(0, 0.0, 0.40), (7, 0.24, 0.40), (12, 0.48, 0.80), (10, 1.10, 0.45), (12, 1.55, 1.60)], goal_roar_tr),
        "goal_trabzonspor.mp3": (65, [(0, 0.0, 0.35), (2, 0.22, 0.35), (5, 0.44, 0.40), (7, 0.75, 0.75), (12, 1.35, 1.40)], goal_roar_tr),
        "goal_madrid_barca.mp3": (64, [(0, 0.0, 0.45), (4, 0.30, 0.45), (7, 0.60, 0.65), (11, 1.05, 0.45), (12, 1.45, 1.60)], goal_roar_en),
        "goal_bayern_dortmund.mp3": (62, [(0, 0.0, 0.35), (5, 0.25, 0.35), (9, 0.50, 0.50), (12, 0.90, 1.50), (12, 2.00, 1.30)], goal_roar_en),
        "goal_premier.mp3": (67, [(0, 0.0, 0.45), (4, 0.26, 0.45), (7, 0.52, 0.55), (12, 0.98, 1.50)], goal_roar_en),
        "goal_default.mp3": (62, [(0, 0.0, 0.45), (4, 0.28, 0.45), (7, 0.56, 0.65), (12, 1.05, 1.45)], goal_roar_tr),
    }
    for fname, (midi, pat, roar) in goal_specs.items():
        pcm = build_goal_fanfare_mp3(6.5, midi, pat, roar)
        write_mp3_mono(GOAL_DIR / fname, pcm)

    print("[Audio] All duo commentary, player callouts, chants .mp3, and goal_music .mp3 generated!")


if __name__ == "__main__":
    asyncio.run(main_async())
