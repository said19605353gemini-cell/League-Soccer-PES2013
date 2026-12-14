#!/usr/bin/env python3
"""
Generate broadcast Turkish & English football commentary (.wav),
club goal celebration anthems (.wav), and in-match stadium chants (.wav).
All outputs are 22050 Hz, 16-bit mono PCM WAV for universal OpenAL support.
"""

import asyncio
import io
import math
import os
import random
import struct
import wave

import av
import edge_tts

SR = 22050
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
SOUNDS_DIR = os.path.join(REPO_ROOT, "data", "media", "sounds")

# ---------------------------------------------------------------------------
# 1. Broadcast Commentary Phrases (Turkish + English)
# ---------------------------------------------------------------------------
COMMENTARY_LINES = {
    "tr": ("tr-TR-AhmetNeural", "+12%", "+4Hz", {
        "kickoff_01": "Hakem düdüğünü çaldı ve dev mücadele başladı!",
        "kickoff_02": "Ve başlama vuruşuyla birlikte maç start aldı!",
        "goal_01": "GOOOOOL! İnanılmaz bir şut, top ağlarla buluştu! Tribünler ayakta!",
        "goal_02": "GOOOOOL! Müthiş bir bitiricilik, harika bir gol!",
        "goal_03": "MÜKEMMEL GOL! Kalecinin yapabileceği hiçbir şey yoktu!",
        "own_goal_01": "Talihsiz bir an, top kendi ağlarına gitti!",
        "shot_01": "Ceza sahasına doğru çok sert bir şut!",
        "shot_02": "Kaleyi yokladı, tehlikeli bir vuruş!",
        "save_01": "Kaleciden olağanüstü bir kurtarış!",
        "post_01": "Direkten döndü! İnanılmaz bir şanssızlık!",
        "attack_01": "Tehlikeli bir hücum gelişiyor!",
        "attack_02": "Savunmanın arkasına harika bir ara pası!",
        "tackle_01": "Kritik bir müdahale, topu söktü aldı!",
        "foul_01": "Hakem oyunu durdurdu, serbest vuruş.",
        "yellow_card_01": "Hakem elini cebine götürdü, sarı kart!",
        "red_card_01": "Kırmızı kart! Oyuncu oyundan ihraç ediliyor!",
        "corner_01": "Top kornere çıktı, köşe vuruşu kullanılacak.",
        "offside_01": "Yardımcı hakemin bayrağı havada, ofsayt.",
        "halftime_01": "İlk yarıyı bitiren düdük çaldı, takımlar soyunma odasına gidiyor.",
        "secondhalf_01": "İkinci yarı az önce başladı!",
        "fulltime_01": "Ve son düdük! Karşılaşma sona erdi!",
    }),
    "en": ("en-GB-RyanNeural", "+12%", "+4Hz", {
        "kickoff_01": "The referee blows his whistle and we are underway!",
        "kickoff_02": "Kick-off! Here we go in a huge fixture today!",
        "goal_01": "GOOOAAAL! Thunderous strike right into the back of the net!",
        "goal_02": "GOOOAAAL! Clinical finishing, and the stadium erupts!",
        "goal_03": "WHAT A GOAL! Unstoppable finish past the keeper!",
        "own_goal_01": "Oh no, an unfortunate deflection straight into his own net!",
        "shot_01": "Fierce strike unleashed toward goal!",
        "shot_02": "Long-range effort, testing the goalkeeper!",
        "save_01": "Sensational save! What reflexes by the goalkeeper!",
        "post_01": "Off the woodwork! Inches away from a stunning goal!",
        "attack_01": "Dangerous attack building with real pace!",
        "attack_02": "Incisive through ball splitting the defence!",
        "tackle_01": "Crunching challenge, wins possession cleanly!",
        "foul_01": "The referee blows for a foul, free kick awarded.",
        "yellow_card_01": "Caution issued, out comes the yellow card!",
        "red_card_01": "Straight red card! He is sent off!",
        "corner_01": "Deflected behind, corner kick coming up.",
        "offside_01": "The flag goes up on the far side, offside.",
        "halftime_01": "And the referee brings an entertaining first half to a close.",
        "secondhalf_01": "The second half is underway!",
        "fulltime_01": "Full time! That is the final whistle!",
    }),
}


def decode_mp3_to_pcm16_mono(mp3_bytes: bytes, target_rate: int = SR) -> bytes:
    container = av.open(io.BytesIO(mp3_bytes), format="mp3")
    resampler = av.AudioResampler(format="s16", layout="mono", rate=target_rate)
    pcm_chunks = []
    max_peak = 1
    samples_all = []
    for frame in container.decode(audio=0):
        out_frames = resampler.resample(frame)
        if not isinstance(out_frames, list):
            out_frames = [out_frames]
        for out_f in out_frames:
            raw = bytes(out_f.planes[0])
            count = len(raw) // 2
            vals = struct.unpack(f"<{count}h", raw)
            for v in vals:
                av_v = abs(v)
                if av_v > max_peak:
                    max_peak = av_v
                samples_all.append(v)
    for out_f in resampler.resample(None):
        raw = bytes(out_f.planes[0])
        count = len(raw) // 2
        vals = struct.unpack(f"<{count}h", raw)
        for v in vals:
            av_v = abs(v)
            if av_v > max_peak:
                max_peak = av_v
            samples_all.append(v)

    # Trim leading/trailing silence (< 250 amplitude) and lightly add stadium booth Presence
    start = 0
    while start < len(samples_all) and abs(samples_all[start]) < 260:
        start += 1
    end = len(samples_all) - 1
    while end > start and abs(samples_all[end]) < 260:
        end -= 1
    trimmed = samples_all[max(0, start - 600): min(len(samples_all), end + 1200)]
    if not trimmed:
        return b""
    gain = min(28500.0 / float(max_peak), 2.5)
    out = struct.pack(
        f"<{len(trimmed)}h",
        *[max(-32767, min(32767, int(v * gain))) for v in trimmed],
    )
    return out


def save_wav(path: str, samples_float: list[float], rate: int = SR) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max((abs(x) for x in samples_float), default=1.0)
    scale = 28500.0 / max(peak, 0.01)
    pcm = struct.pack(
        f"<{len(samples_float)}h",
        *[max(-32767, min(32767, int(x * scale))) for x in samples_float],
    )
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(pcm)


def save_wav_bytes(path: str, pcm_bytes: bytes, rate: int = SR) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(pcm_bytes)


async def synth_commentary() -> None:
    sem = asyncio.Semaphore(4)

    async def gen_one(lang: str, voice: str, rate_str: str, pitch_str: str, key: str, text: str) -> None:
        out_path = os.path.join(SOUNDS_DIR, "commentary", lang, f"{key}.wav")
        if os.path.exists(out_path) and os.path.getsize(out_path) > 4000:
            return
        async with sem:
            for attempt in range(3):
                try:
                    comm = edge_tts.Communicate(text, voice, rate=rate_str, pitch=pitch_str)
                    mp3_buf = bytearray()
                    async for chunk in comm.stream():
                        if chunk["type"] == "audio":
                            mp3_buf.extend(chunk["data"])
                    pcm = decode_mp3_to_pcm16_mono(bytes(mp3_buf))
                    if pcm:
                        save_wav_bytes(out_path, pcm)
                        return
                except Exception as exc:
                    if attempt == 2:
                        print(f"[warn] TTS failed for {lang}/{key}: {exc}")
                    await asyncio.sleep(0.8)

    tasks = []
    for lang, (voice, rate_str, pitch_str, phrases) in COMMENTARY_LINES.items():
        for key, text in phrases.items():
            tasks.append(gen_one(lang, voice, rate_str, pitch_str, key, text))
    await asyncio.gather(*tasks)


# ---------------------------------------------------------------------------
# 2. Stadium Synthesis Helpers (Horns, Brass, Drums, Crowd Roar, Reverb)
# ---------------------------------------------------------------------------
def midi_to_hz(midi: float) -> float:
    return 440.0 * (2.0 ** ((midi - 69.0) / 12.0))


def add_brass_note(buf: list[float], t_start: float, dur: float, midi: float, amp: float = 0.25) -> None:
    i0 = int(t_start * SR)
    n = int(dur * SR)
    freq = midi_to_hz(midi)
    attack = max(1, int(0.028 * SR))
    release = max(1, int(0.06 * SR))
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        env = 1.0
        if k < attack:
            env = k / attack
        elif k > n - release:
            env = max(0.0, (n - k) / release)
        # Warm stadium brass / horn harmonic spectrum with slight detuned chorus
        ph1 = 2.0 * math.pi * freq * t
        ph2 = 2.0 * math.pi * (freq * 1.004) * t
        w = (
            0.55 * math.sin(ph1)
            + 0.30 * math.sin(2.0 * ph1)
            + 0.16 * math.sin(3.0 * ph1)
            + 0.09 * math.sin(4.0 * ph1)
            + 0.32 * math.sin(ph2)
        )
        buf[idx] += amp * env * w


def add_kick_drum(buf: list[float], t_start: float, amp: float = 0.48) -> None:
    i0 = int(t_start * SR)
    n = int(0.24 * SR)
    phase = 0.0
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        f = 135.0 * math.exp(-t * 19.0) + 46.0
        phase += 2.0 * math.pi * f / SR
        env = math.exp(-t * 11.5)
        buf[idx] += amp * env * math.sin(phase)


def add_snare_clap(buf: list[float], t_start: float, rng: random.Random, amp: float = 0.22) -> None:
    i0 = int(t_start * SR)
    n = int(0.14 * SR)
    lp = 0.0
    for k in range(n):
        idx = i0 + k
        if idx >= len(buf):
            break
        t = k / SR
        env = math.exp(-t * 22.0)
        white = rng.uniform(-1.0, 1.0)
        lp = lp * 0.55 + white * 0.45
        buf[idx] += amp * env * (white - lp * 0.5 + 0.35 * math.sin(2.0 * math.pi * 185.0 * t))


def add_crowd_bed(buf: list[float], rng: random.Random, level: float = 0.22, swell_hz: float = 0.25) -> None:
    b0 = b1 = b2 = 0.0
    fade = int(0.25 * SR)
    total = len(buf)
    for idx in range(total):
        t = idx / SR
        w = rng.uniform(-1.0, 1.0)
        # Warm pink-ish roar noise
        b0 = 0.996 * b0 + w * 0.06
        b1 = 0.985 * b1 + w * 0.14
        b2 = 0.880 * b2 + w * 0.25
        roar = (b0 * 1.4 + b1 * 0.9 + b2 * 0.5)
        edge = 1.0
        if idx < fade:
            edge = idx / fade
        elif idx > total - fade:
            edge = (total - idx) / fade
        mod = 0.78 + 0.22 * math.sin(2.0 * math.pi * swell_hz * t)
        buf[idx] += roar * level * mod * edge


def apply_stadium_echo(buf: list[float], wet: float = 0.28) -> list[float]:
    d1 = int(0.115 * SR)
    d2 = int(0.215 * SR)
    out = buf[:]
    for i in range(len(buf)):
        e = 0.0
        if i >= d1:
            e += 0.55 * buf[i - d1]
        if i >= d2:
            e += 0.35 * buf[i - d2]
        out[i] += wet * e
    return out


def synthesize_goal_music() -> None:
    rng = random.Random(42)
    tracks = {
        # Fenerbahce: energetic brass chant + triumphant driving beat
        "goal_fenerbahce": (132.0, [
            (0.0, 0.45, 67), (0.5, 0.45, 67), (1.0, 0.75, 71), (1.8, 0.45, 69),
            (2.3, 0.45, 71), (2.8, 0.95, 74), (3.8, 0.45, 72), (4.3, 0.45, 71),
            (4.8, 1.15, 69), (6.1, 0.45, 67), (6.6, 0.45, 71), (7.1, 1.3, 74),
        ]),
        # Galatasaray: stadium synth/brass riff + fast double kick celebration
        "goal_galatasaray": (138.0, [
            (0.0, 0.38, 64), (0.4, 0.38, 67), (0.8, 0.45, 72), (1.3, 0.35, 71),
            (1.7, 0.75, 69), (2.6, 0.38, 67), (3.0, 0.38, 72), (3.4, 0.95, 76),
            (4.5, 0.40, 74), (4.95, 0.40, 72), (5.4, 1.25, 71), (6.8, 1.4, 72),
        ]),
        # Besiktas: rhythmic ultras stomp + bold minor brass fanfare
        "goal_besiktas": (128.0, [
            (0.0, 0.50, 62), (0.55, 0.40, 65), (1.0, 0.80, 69), (1.9, 0.40, 67),
            (2.35, 0.40, 65), (2.8, 0.90, 64), (3.85, 0.45, 62), (4.35, 0.45, 67),
            (4.85, 1.10, 69), (6.1, 0.55, 72), (6.7, 1.4, 74),
        ]),
        # Trabzonspor: rapid energetic Black Sea cadence
        "goal_trabzonspor": (144.0, [
            (0.0, 0.30, 69), (0.32, 0.30, 71), (0.64, 0.30, 72), (0.96, 0.45, 74),
            (1.45, 0.30, 72), (1.78, 0.30, 71), (2.10, 0.55, 69), (2.75, 0.30, 71),
            (3.08, 0.30, 72), (3.40, 0.30, 74), (3.72, 0.65, 76), (4.45, 0.35, 74),
            (4.85, 0.35, 72), (5.25, 1.10, 69),
        ]),
        # Real/Barca/Euro Giants: grand seven-nation/stadium bass-brass drop
        "goal_madrid_barca": (124.0, [
            (0.0, 0.65, 64), (0.75, 0.35, 64), (1.15, 0.40, 67), (1.60, 0.40, 64),
            (2.05, 0.40, 62), (2.50, 0.85, 60), (3.45, 1.05, 59),
            (4.65, 0.65, 64), (5.40, 0.35, 64), (5.80, 0.40, 67), (6.25, 0.40, 64),
            (6.70, 0.40, 62), (7.15, 0.70, 64), (7.90, 1.20, 67),
        ]),
        # Premier League anthem blast
        "goal_premier": (134.0, [
            (0.0, 0.45, 60), (0.50, 0.45, 64), (1.00, 0.60, 67), (1.70, 0.40, 72),
            (2.15, 0.90, 71), (3.15, 0.45, 67), (3.65, 0.45, 69), (4.15, 1.15, 72),
            (5.45, 0.50, 74), (6.00, 1.35, 76),
        ]),
        # Bundesliga / Bayern Brass Blast
        "goal_bayern_dortmund": (140.0, [
            (0.0, 0.35, 67), (0.38, 0.35, 64), (0.76, 0.35, 60), (1.14, 0.55, 67),
            (1.75, 0.35, 69), (2.15, 0.35, 67), (2.55, 0.80, 64),
            (3.45, 0.35, 67), (3.85, 0.35, 72), (4.25, 0.40, 71), (4.70, 0.90, 69),
            (5.70, 0.45, 74), (6.20, 1.25, 72),
        ]),
        # Universal Stadium Goal Horn + Celebration Anthem
        "goal_default": (130.0, [
            (0.0, 0.95, 65), (1.05, 0.35, 69), (1.45, 0.35, 72), (1.90, 1.05, 77),
            (3.10, 0.45, 76), (3.60, 0.45, 74), (4.10, 1.15, 72),
            (5.40, 0.50, 69), (5.95, 1.40, 72),
        ]),
    }

    for name, (bpm, melody) in tracks.items():
        path = os.path.join(SOUNDS_DIR, "goal_music", f"{name}.wav")
        dur = 10.5
        buf = [0.0] * int(dur * SR)
        beat = 60.0 / bpm
        # Driving stadium drums across the whole track
        t = 0.0
        b_idx = 0
        while t < dur - 0.5:
            add_kick_drum(buf, t, amp=0.52)
            if b_idx % 2 == 1:
                add_snare_clap(buf, t, rng, amp=0.28)
            add_snare_clap(buf, t + beat * 0.5, rng, amp=0.14)
            t += beat
            b_idx += 1
        # Repeat/harmony stadium brass melody
        for rep_offset in (0.0, 4.2 if name == "goal_trabzonspor" else 0.0):
            if rep_offset > 0.0:
                continue
        for t0, ndur, midi in melody:
            add_brass_note(buf, t0, ndur, midi, amp=0.30)
            add_brass_note(buf, t0, ndur, midi - 12, amp=0.18)
        # Encore octave hit near end
        last_t, last_d, last_m = melody[-1]
        if last_t + last_d < 9.0:
            add_brass_note(buf, last_t + last_d + 0.15, 1.5, last_m, amp=0.26)
            add_brass_note(buf, last_t + last_d + 0.15, 1.5, last_m + 7, amp=0.18)
        add_crowd_bed(buf, rng, level=0.26, swell_hz=0.4)
        out = apply_stadium_echo(buf, wet=0.30)
        save_wav(path, out)


def synthesize_crowd_chants() -> None:
    rng = random.Random(99)
    # 1. Ultras Bass Drum & Clap Cadence + Crowd Chant ("Boom Boom Clap!" + crowd swell)
    dur = 12.0
    buf = [0.0] * int(dur * SR)
    step = 0.5
    t = 0.0
    beat = 0
    while t < dur - 0.4:
        m = beat % 4
        if m in (0, 1):
            add_kick_drum(buf, t, amp=0.42)
        elif m == 2:
            add_snare_clap(buf, t, rng, amp=0.32)
        elif m == 3 and (beat // 4) % 2 == 1:
            add_kick_drum(buf, t, amp=0.28)
        t += step
        beat += 1
    add_crowd_bed(buf, rng, level=0.34, swell_hz=0.35)
    save_wav(os.path.join(SOUNDS_DIR, "chants", "chant_drums.wav"), apply_stadium_echo(buf, 0.25))

    # 2. Classic "Ole Ole Ole!" Stadium Horn/Chant Loop
    buf2 = [0.0] * int(dur * SR)
    ole_notes = [
        (0.2, 0.35, 67), (0.6, 0.35, 69), (1.0, 0.70, 72),
        (2.0, 0.35, 71), (2.4, 0.35, 69), (2.8, 0.75, 67),
        (4.0, 0.35, 67), (4.4, 0.35, 69), (4.8, 0.70, 72),
        (5.8, 0.45, 74), (6.3, 0.90, 72),
        (8.0, 0.35, 67), (8.4, 0.35, 69), (8.8, 0.75, 72),
        (9.8, 0.35, 71), (10.2, 0.35, 69), (10.6, 0.85, 67),
    ]
    for t0, d, midi in ole_notes:
        add_brass_note(buf2, t0, d, midi, amp=0.16)
        add_brass_note(buf2, t0, d, midi - 12, amp=0.12)
    t = 0.0
    while t < dur - 0.5:
        add_kick_drum(buf2, t, amp=0.28)
        add_snare_clap(buf2, t + 0.5, rng, amp=0.18)
        t += 1.0
    add_crowd_bed(buf2, rng, level=0.32, swell_hz=0.28)
    save_wav(os.path.join(SOUNDS_DIR, "chants", "chant_ole.wav"), apply_stadium_echo(buf2, 0.32))

    # 3. Attacking Stadium Anthem ("Haydi / Forward" Chorus Brass + Roar)
    buf3 = [0.0] * int(dur * SR)
    ant_notes = [
        (0.2, 0.8, 64), (1.1, 0.4, 67), (1.6, 0.9, 69), (2.7, 0.8, 71),
        (3.8, 0.8, 72), (4.8, 0.4, 71), (5.3, 1.1, 69),
        (6.8, 0.8, 64), (7.7, 0.4, 67), (8.2, 0.9, 69), (9.3, 1.3, 72),
    ]
    for t0, d, midi in ant_notes:
        add_brass_note(buf3, t0, d, midi, amp=0.17)
        add_brass_note(buf3, t0, d, midi - 12, amp=0.11)
    t = 0.0
    while t < dur - 0.4:
        add_kick_drum(buf3, t, amp=0.32)
        t += 0.66
    add_crowd_bed(buf3, rng, level=0.33, swell_hz=0.33)
    save_wav(os.path.join(SOUNDS_DIR, "chants", "chant_anthem.wav"), apply_stadium_echo(buf3, 0.32))


def main() -> None:
    print("Generating TR & EN broadcast commentary...")
    asyncio.run(synth_commentary())
    print("Synthesizing club goal music...")
    synthesize_goal_music()
    print("Synthesizing in-match stadium chants...")
    synthesize_crowd_chants()
    total = 0
    for sub in ("commentary/tr", "commentary/en", "goal_music", "chants"):
        d = os.path.join(SOUNDS_DIR, sub)
        files = [f for f in os.listdir(d) if f.endswith(".wav")] if os.path.isdir(d) else []
        print(f"  {sub}: {len(files)} wav files")
        total += len(files)
    print(f"Done! Total generated WAV assets: {total}")


if __name__ == "__main__":
    main()
