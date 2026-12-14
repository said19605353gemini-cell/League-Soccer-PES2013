#!/usr/bin/env python3
"""Generate lively TR/EN match commentary clips and audible club stadium marches."""

import asyncio
import io
import math
import os
import random
import struct
import wave
from typing import List, Tuple

import av
import edge_tts

SOUNDS_DIR = r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer\data\media\sounds"
COMM_TR_DIR = os.path.join(SOUNDS_DIR, "commentary", "tr")
COMM_EN_DIR = os.path.join(SOUNDS_DIR, "commentary", "en")
CHANTS_DIR = os.path.join(SOUNDS_DIR, "chants")
SR = 22050


def write_wav_mono(path: str, samples: List[float], target_peak: float = 0.90):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max((abs(s) for s in samples), default=1.0)
    if peak < 1e-6:
        peak = 1.0
    scale = target_peak / peak
    raw = bytearray(len(samples) * 2)
    for i, s in enumerate(samples):
        v = int(max(-32767, min(32767, round(s * scale * 32767.0))))
        struct.pack_into("<h", raw, i * 2, v)
    with wave.open(path, "wb") as wf:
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
    # Trim leading/trailing near-silence
    thresh = 0.015
    i0 = 0
    while i0 < len(out) and abs(out[i0]) < thresh:
        i0 += 1
    i1 = len(out) - 1
    while i1 > i0 and abs(out[i1]) < thresh:
        i1 -= 1
    pad = int(0.05 * SR)
    i0 = max(0, i0 - pad)
    i1 = min(len(out), i1 + pad)
    return out[i0:i1]


def build_stadium_march(duration_sec: float, bpm: float, fanfare_notes: List[int],
                        chant_clips: List[List[float]]) -> List[float]:
    """Synthesize rhythmic stadium bass-drum + brass march + crowd bed + layered chant shouts."""
    n = int(duration_sec * SR)
    buf = [0.0] * n
    rng = random.Random(int(bpm * 100))

    # 1. Filtered warm stadium crowd roar bed (pink-ish noise modulated gently)
    lp1, lp2 = 0.0, 0.0
    for i in range(n):
        w = rng.random() * 2.0 - 1.0
        lp1 = lp1 * 0.90 + w * 0.10
        lp2 = lp2 * 0.97 + w * 0.03
        sw = 0.85 + 0.15 * math.sin(2.0 * math.pi * 0.45 * (i / SR))
        buf[i] += (lp1 * 0.14 + lp2 * 0.18) * sw

    # 2. Stadium bass-drum + snare/clap march beat
    beat = 60.0 / bpm
    t_drum = 0.0
    step = 0
    while t_drum < duration_sec - 0.15:
        i0 = int(t_drum * SR)
        # Boom-boom clap pattern
        if step % 4 in (0, 1, 2):
            dur_k = int(0.22 * SR)
            ph = 0.0
            for k in range(dur_k):
                if i0 + k >= n:
                    break
                tk = k / SR
                f = 48.0 + 78.0 * math.exp(-tk * 26.0)
                ph += 2.0 * math.pi * f / SR
                env = math.exp(-tk * 11.0) * min(1.0, tk / 0.003)
                buf[i0 + k] += math.sin(ph) * env * 0.48
        if step % 4 in (2, 3):
            dur_c = int(0.14 * SR)
            for k in range(dur_c):
                if i0 + k >= n:
                    break
                tk = k / SR
                noise = (rng.random() * 2.0 - 1.0)
                burst = 1.0 if (k % 170 < 75 and tk < 0.035) else 0.55
                buf[i0 + k] += noise * math.exp(-tk * 22.0) * burst * 0.28
        step += 1
        t_drum += beat * 0.5

    # 3. Brass stadium march fanfare riff (trumpet-style horn harmonics)
    note_dur = beat * 0.9
    for idx, midi in enumerate(fanfare_notes):
        if midi <= 0:
            continue
        t_note = (idx % 16) * (beat * 0.5)
        while t_note < duration_sec - note_dur:
            i0 = int(t_note * SR)
            freq = 440.0 * (2.0 ** ((midi - 69) / 12.0))
            nd = int(note_dur * SR)
            for k in range(nd):
                if i0 + k >= n:
                    break
                tk = k / SR
                env = min(1.0, tk / 0.025) * math.exp(-tk * 2.4) * min(1.0, (note_dur - tk) / 0.04)
                brass = (math.sin(2.0 * math.pi * freq * tk) * 0.50 +
                         math.sin(2.0 * math.pi * 2.0 * freq * tk) * 0.30 +
                         math.sin(2.0 * math.pi * 3.0 * freq * tk) * 0.16)
                buf[i0 + k] += brass * env * 0.24
            t_note += 8.0 * beat

    # 4. Layer crowd vocal shouts with multi-voice stadium chorus & slapback echo
    if chant_clips:
        repeat_period = duration_sec / max(2, len(chant_clips))
        for c_idx in range(max(2, len(chant_clips))):
            clip = chant_clips[c_idx % len(chant_clips)]
            t_start = 0.6 + c_idx * repeat_period
            if t_start + 1.0 >= duration_sec:
                break
            i_start = int(t_start * SR)
            # Stack 3 slightly offset voices + 95ms stadium echo
            offsets = [(0, 0.42), (int(0.028 * SR), 0.30), (int(0.062 * SR), 0.24),
                       (int(0.115 * SR), 0.18), (int(0.190 * SR), 0.12)]
            for off, amp in offsets:
                for k, sample in enumerate(clip):
                    idx = i_start + off + k
                    if 0 <= idx < n:
                        buf[idx] += sample * amp

    # Seamless loop crossfade edges
    xf = int(0.15 * SR)
    for k in range(xf):
        t = k / xf
        buf[k] *= t
        buf[-1 - k] *= t
    return buf


async def generate_all():
    tr_voice = "tr-TR-AhmetNeural"
    en_voice = "en-GB-RyanNeural"

    tr_clips = [
        ("good_shot_01.wav", "İyi şut! Kaleyi çok iyi yokladı!"),
        ("good_shot_02.wav", "Müthiş vurdu! Harika bir şut geldi!"),
        ("good_shot_03.wav", "Köşeye çok etkili bir vuruş!"),
        ("good_shot_04.wav", "Füze gibi bir şut çıkardı, tribünler ayakta!"),
        ("good_shot_05.wav", "Üst köşeye nefis bir deneme!"),
        ("close_miss_01.wav", "Direğin hemen yanından auta gitti!"),
        ("close_miss_02.wav", "Çok yaklaştı, santimlerle kaçtı!"),
        ("close_miss_03.wav", "Harika vurdu ama top az farkla dışarıda!"),
        ("good_pass_01.wav", "Harika bir ara pası!"),
        ("good_pass_02.wav", "Çok şık bir pas, savunmayı tek hamlede yardı!"),
        ("good_pass_03.wav", "Mükemmel pas alışverişi!"),
        ("good_pass_04.wav", "Oyunu çok güzel açtı!"),
        ("cross_01.wav", "Ceza sahasına tehlikeli bir orta!"),
        ("cross_02.wav", "İçeriye çok güzel bir orta geldi!"),
        ("cross_03.wav", "Kanattan nefis bir orta!"),
        ("save_02.wav", "Müthiş bir kurtarış! Kaleci kalesinde devleşti!"),
        ("save_03.wav", "İnanılmaz bir refleks, gole izin vermedi!"),
        ("post_02.wav", "Direkten döndü! İnanılmaz bir an, kaleci şanslıydı!"),
        ("ambient_01.wav", "Sahada tempo giderek yükseliyor, iki takım da gol arıyor!"),
        ("ambient_02.wav", "Tribünlerde muhteşem bir atmosfer var, harika bir futbol gecesi!"),
        ("ambient_03.wav", "Orta sahada çok sert bir mücadele izliyoruz!"),
        ("ambient_04.wav", "Baskıyı artırdılar, savunma açık vermemeye çalışıyor!"),
        ("ambient_05.wav", "Hızlı paslarla rakip yarı alana yerleşiyorlar!"),
        ("ambient_06.wav", "İki taraf da bugün kazanmak için her şeyini ortaya koyuyor!"),
        ("fb_ambient_01.wav", "Kadıköy ruhu sahada, Fenerbahçe taraftarı takımını coşturuyor!"),
        ("fb_ambient_02.wav", "Sarı lacivertliler tribün desteğiyle rakip kalede baskı kuruyor!"),
        ("fb_ambient_03.wav", "Fenerbahçe hücum hattı bugün çok iştahlı görünüyor!"),
    ]

    en_clips = [
        ("good_shot_01.wav", "Good shot! That really tested the keeper!"),
        ("good_shot_02.wav", "What a strike! Brilliant effort on goal!"),
        ("good_shot_03.wav", "Aimed right for the corner with real power!"),
        ("good_shot_04.wav", "Screamer of a shot, fans on their feet!"),
        ("good_shot_05.wav", "Curled toward the top corner, lovely technique!"),
        ("close_miss_01.wav", "Just past the post, so close!"),
        ("close_miss_02.wav", "Inches away from a stunning goal!"),
        ("close_miss_03.wav", "Great strike, narrowly wide of the woodwork!"),
        ("good_pass_01.wav", "Brilliant through ball!"),
        ("good_pass_02.wav", "What a clever pass to split the defense!"),
        ("good_pass_03.wav", "Crisp, intelligent passing move!"),
        ("good_pass_04.wav", "Wonderful vision to open up the pitch!"),
        ("cross_01.wav", "Dangerous cross whipped into the box!"),
        ("cross_02.wav", "Great delivery from the wing!"),
        ("cross_03.wav", "Inviting cross into the danger area!"),
        ("save_02.wav", "Superb save! The goalkeeper stood tall!"),
        ("save_03.wav", "Incredible reflexes to keep that out!"),
        ("post_02.wav", "Off the woodwork! What a dramatic moment!"),
        ("ambient_01.wav", "The tempo is rising here, both sides pushing for a breakthrough!"),
        ("ambient_02.wav", "Electric atmosphere inside the stadium tonight!"),
        ("ambient_03.wav", "Fierce midfield battle unfolding right now!"),
        ("ambient_04.wav", "Relentless pressure in attack, defense holding firm so far!"),
        ("ambient_05.wav", "Quick combinations moving the ball into dangerous areas!"),
        ("ambient_06.wav", "Both teams showing great quality and determination today!"),
    ]

    for fn, txt in tr_clips:
        pcm = await tts_to_pcm(txt, tr_voice, "+14%", "+2Hz")
        write_wav_mono(os.path.join(COMM_TR_DIR, fn), pcm, target_peak=0.92)
    print(f"Generated {len(tr_clips)} lively TR commentary clips.")

    for fn, txt in en_clips:
        pcm = await tts_to_pcm(txt, en_voice, "+12%", "+1Hz")
        write_wav_mono(os.path.join(COMM_EN_DIR, fn), pcm, target_peak=0.92)
    print(f"Generated {len(en_clips)} lively EN commentary clips.")

    # Club Stadium Marches & Chants
    chant_specs = [
        ("fb_chant_1.wav", 118.0, [64, 0, 64, 67, 69, 0, 67, 64, 62, 0, 64, 67, 64, 0, 0, 0],
         tr_voice, ["Haydi Fener, saldır Kanarya! Sarı lacivert en büyük!", "Fenerbahçe gol gol gol!"]),
        ("fb_chant_2.wav", 122.0, [67, 0, 67, 71, 72, 0, 71, 67, 65, 0, 67, 69, 67, 0, 0, 0],
         tr_voice, ["Şampiyonluk yakışır sana, Kadıköy arkanda Fenerbahçe!", "İleri Kanarya!"]),
        ("fb_chant_3.wav", 120.0, [60, 0, 64, 67, 72, 0, 71, 69, 67, 0, 65, 64, 62, 0, 60, 0],
         tr_voice, ["Yaşa Fenerbahçe! Çubuklu ruhuyla ileri!", "Sarı lacivert şampiyon!"]),

        ("gs_chant_1.wav", 120.0, [62, 0, 65, 69, 72, 0, 70, 69, 67, 0, 65, 64, 62, 0, 0, 0],
         tr_voice, ["Cimbom bom, saldır Aslanım! Şampiyon Galatasaray!", "Haydi Cimbom gol!"]),
        ("gs_chant_2.wav", 124.0, [65, 0, 69, 72, 74, 0, 72, 69, 67, 0, 69, 72, 69, 0, 0, 0],
         tr_voice, ["Sarı kırmızı aşkıyla ileri Aslantepe!", "Şampiyon Cimbom!"]),
        ("gs_chant_3.wav", 118.0, [60, 0, 64, 67, 69, 0, 67, 65, 64, 0, 62, 64, 60, 0, 0, 0],
         tr_voice, ["Haydi Galatasaray, kükre sahada!"]),

        ("bjk_chant_1.wav", 122.0, [64, 0, 67, 71, 74, 0, 72, 71, 69, 0, 67, 66, 64, 0, 0, 0],
         tr_voice, ["Siyah beyaz, Kartal gol gol gol! Beşiktaşım!", "Haydi Kara Kartal!"]),
        ("bjk_chant_2.wav", 120.0, [62, 0, 66, 69, 74, 0, 72, 69, 67, 0, 66, 64, 62, 0, 0, 0],
         tr_voice, ["Şampiyon Beşiktaş, saldır durma!"]),
        ("bjk_chant_3.wav", 126.0, [64, 64, 67, 0, 69, 0, 71, 69, 67, 0, 64, 62, 64, 0, 0, 0],
         tr_voice, ["İnönü inliyor, Kara Kartal geliyor!"]),

        ("ts_chant_1.wav", 124.0, [62, 0, 65, 69, 70, 0, 69, 67, 65, 0, 64, 62, 60, 0, 62, 0],
         tr_voice, ["Bize her yer Trabzon! Bordo mavi fırtına!"]),
        ("ts_chant_2.wav", 120.0, [60, 0, 63, 67, 70, 0, 68, 67, 65, 0, 63, 62, 60, 0, 0, 0],
         tr_voice, ["Haydi Trabzonspor, Karadeniz fırtınası!"]),
        ("ts_chant_3.wav", 122.0, [65, 0, 69, 72, 70, 0, 69, 67, 65, 0, 67, 65, 62, 0, 0, 0],
         tr_voice, ["Bordo mavi şampiyonluk yolu!"]),

        ("chant_drums.wav", 120.0, [60, 0, 67, 0, 64, 0, 67, 0, 69, 0, 67, 64, 60, 0, 0, 0],
         en_voice, ["Ole, ole, ole! Come on!", "Go, go, go!"]),
        ("chant_ole.wav", 124.0, [64, 0, 67, 69, 71, 0, 69, 67, 64, 0, 62, 64, 60, 0, 0, 0],
         en_voice, ["Ole, ole, ole, champions!"]),
        ("chant_anthem.wav", 118.0, [60, 0, 64, 67, 72, 0, 71, 69, 67, 0, 65, 64, 62, 0, 0, 0],
         en_voice, ["Attack! Shoot! Hear the stadium roar!"]),
    ]

    for fname, bpm, riff, voice, shouts in chant_specs:
        voice_pcms = [await tts_to_pcm(s, voice, "+8%", "-2Hz") for s in shouts]
        march_pcm = build_stadium_march(12.0, bpm, riff, voice_pcms)
        write_wav_mono(os.path.join(CHANTS_DIR, fname), march_pcm, target_peak=0.90)
    print(f"Generated {len(chant_specs)} club stadium marches & chants.")


def main():
    asyncio.run(generate_all())


if __name__ == "__main__":
    main()
