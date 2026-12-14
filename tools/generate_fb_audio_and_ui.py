#!/usr/bin/env python3
"""
Generate:
1. Fenerbahce player-name Turkish commentary calls & goal calls (p_<dbid>.wav, p_<dbid>_goal.wav)
2. Fenerbahce-specific Turkish announcer remarks & crowd chants + enhanced goal music
3. Authentic PES 2013 settings.exe controller diagram & button icon BMPs in data/media/config_ui/
"""

import asyncio
import io
import math
import os
import random
import sqlite3
import struct
import wave

import av
import edge_tts
from PIL import Image, ImageDraw, ImageFont

SR = 22050
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
SOUNDS_DIR = os.path.join(REPO_ROOT, "data", "media", "sounds")
CONFIG_UI_DIR = os.path.join(REPO_ROOT, "data", "media", "config_ui")
DB_PATH = os.path.join(REPO_ROOT, "data", "databases", "default", "database.sqlite")


def decode_mp3_to_pcm16_float(mp3_bytes: bytes, rate: int = SR) -> list[float]:
    container = av.open(io.BytesIO(mp3_bytes), format="mp3")
    resampler = av.AudioResampler(format="s16", layout="mono", rate=rate)
    samples = []
    for frame in container.decode(audio=0):
        out_frames = resampler.resample(frame)
        if not isinstance(out_frames, list):
            out_frames = [out_frames]
        for out_f in out_frames:
            raw = bytes(out_f.planes[0])
            vals = struct.unpack(f"<{len(raw)//2}h", raw)
            samples.extend(v / 32768.0 for v in vals)
    for out_f in resampler.resample(None):
        raw = bytes(out_f.planes[0])
        vals = struct.unpack(f"<{len(raw)//2}h", raw)
        samples.extend(v / 32768.0 for v in vals)
    start = 0
    while start < len(samples) and abs(samples[start]) < 0.008:
        start += 1
    end = len(samples) - 1
    while end > start and abs(samples[end]) < 0.008:
        end -= 1
    trimmed = samples[max(0, start - 500): min(len(samples), end + 900)]
    return trimmed


def save_wav_float(path: str, buf: list[float], rate: int = SR) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max((abs(x) for x in buf), default=1.0)
    scale = 28500.0 / max(peak, 0.01)
    pcm = struct.pack(
        f"<{len(buf)}h",
        *[max(-32767, min(32767, int(x * scale))) for x in buf],
    )
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(pcm)


async def tts_float(text: str, voice: str = "tr-TR-AhmetNeural", rate: str = "+12%", pitch: str = "+4Hz") -> list[float]:
    for attempt in range(3):
        try:
            comm = edge_tts.Communicate(text, voice, rate=rate, pitch=pitch)
            mp3_buf = bytearray()
            async for chunk in comm.stream():
                if chunk["type"] == "audio":
                    mp3_buf.extend(chunk["data"])
            return decode_mp3_to_pcm16_float(bytes(mp3_buf))
        except Exception:
            if attempt == 2:
                return []
            await asyncio.sleep(0.6)
    return []


async def generate_fb_commentary_and_voices() -> None:
    conn = sqlite3.connect(DB_PATH)
    cur = conn.cursor()
    cur.execute("SELECT id, name FROM teams WHERE lower(name) LIKE '%fenerbah%' LIMIT 1")
    team_row = cur.fetchone()
    fb_players = []
    if team_row:
        fb_id = team_row[0]
        cur.execute("SELECT id, firstname, lastname FROM players WHERE team_id = ? ORDER BY formationorder", (fb_id,))
        fb_players = cur.fetchall()
    conn.close()

    sem = asyncio.Semaphore(5)

    async def gen_clip(out_path: str, text: str, voice: str = "tr-TR-AhmetNeural", rate: str = "+14%", pitch: str = "+5Hz") -> None:
        if os.path.exists(out_path) and os.path.getsize(out_path) > 3500:
            return
        async with sem:
            samples = await tts_float(text, voice, rate, pitch)
            if samples:
                save_wav_float(out_path, samples)

    tasks = []
    # Player name calls + goal calls
    for pid, fn, ln in fb_players:
        full = f"{fn} {ln}".strip() if fn else ln
        spoken_short = ln if len(ln) >= 4 else full
        tasks.append(
            gen_clip(
                os.path.join(SOUNDS_DIR, "commentary", "tr", "players", f"p_{pid}.wav"),
                f"{full}!",
                rate="+16%",
                pitch="+4Hz",
            )
        )
        tasks.append(
            gen_clip(
                os.path.join(SOUNDS_DIR, "commentary", "tr", "players_goal", f"p_{pid}_goal.wav"),
                f"{spoken_short}! GOOOOOOL! {full} topu ağlara gönderdi!",
                rate="+18%",
                pitch="+9Hz",
            )
        )

    # Fenerbahce team remarks
    fb_remarks = {
        "fb_kickoff_01": "Kadıköy'de muhteşem bir atmosfer! Fenerbahçe taraftarının desteğiyle mücadele başladı!",
        "fb_attack_01": "Fenerbahçe çok hızlı çıkıyor! Sarı-Lacivertlilerde büyük tehlike!",
        "fb_attack_02": "Fenerbahçe rakip yarı alanda baskıyı artırdı, harika paslaşma!",
        "fb_goal_01": "GOOOOOL! Fenerbahçe öne geçiyor, Kadıköy tribünleri yıkılıyor!",
        "fb_goal_02": "MÜTHİŞ GOL! Sarı-Lacivertli taraftarlar ayakta!",
    }
    for key, txt in fb_remarks.items():
        tasks.append(
            gen_clip(
                os.path.join(SOUNDS_DIR, "commentary", "tr", f"{key}.wav"),
                txt,
                rate="+14%",
                pitch="+6Hz",
            )
        )

    await asyncio.gather(*tasks)
    print(f"Generated Fenerbahce player & club commentary for {len(fb_players)} players.")

    # Synthesize Fenerbahce Chants with multi-voice crowd chorus + drums + stadium reverb
    crowd_phrases = [
        ("fb_chant_1", "Fener! Fener! En büyük Fener!", 0.45),
        ("fb_chant_2", "Haydi Fener, bastır Fener! Sarı Lacivert!", 0.50),
        ("fb_chant_3", "Yaşa Fenerbahçe! Şampiyon Fenerbahçe!", 0.55),
    ]
    rng = random.Random(1907)
    for cname, phrase, step in crowd_phrases:
        v1 = await tts_float(phrase, "tr-TR-AhmetNeural", "+4%", "-2Hz")
        v2 = await tts_float(phrase, "tr-TR-AhmetNeural", "+0%", "+2Hz")
        v3 = await tts_float(phrase, "tr-TR-EmelNeural", "+2%", "-4Hz")
        dur = 12.0
        buf = [0.0] * int(dur * SR)
        # Massive ultras bass drum + claps
        t = 0.0
        beat = 0
        while t < dur - 0.35:
            i0 = int(t * SR)
            n = int(0.24 * SR)
            ph = 0.0
            is_clap = (beat % 4 == 2)
            for k in range(n):
                if i0 + k >= len(buf):
                    break
                tk = k / SR
                if not is_clap:
                    f = 132.0 * math.exp(-tk * 18.0) + 46.0
                    ph += 2.0 * math.pi * f / SR
                    buf[i0 + k] += 0.45 * math.exp(-tk * 11.0) * math.sin(ph)
                else:
                    buf[i0 + k] += 0.25 * math.exp(-tk * 22.0) * rng.uniform(-1.0, 1.0)
            t += step
            beat += 1

        # Crowd noise bed + multi-layer chorus voices (repeats twice across 12s)
        b0 = b1 = 0.0
        for idx in range(len(buf)):
            w = rng.uniform(-1.0, 1.0)
            b0 = 0.995 * b0 + w * 0.07
            b1 = 0.978 * b1 + w * 0.16
            buf[idx] += (b0 * 1.4 + b1 * 0.7) * 0.34

        for rep_t in (0.4, 6.2):
            for offset_s, voice_track, weight in ((0.0, v1, 0.36), (0.04, v2, 0.30), (0.09, v3, 0.26)):
                s_idx = int((rep_t + offset_s) * SR)
                for k, val in enumerate(voice_track):
                    if s_idx + k < len(buf):
                        buf[s_idx + k] += val * weight

        # Stadium reverb feedback
        d1, d2 = int(0.095 * SR), int(0.185 * SR)
        out = buf[:]
        for i in range(len(buf)):
            e = (0.52 * buf[i - d1] if i >= d1 else 0.0) + (0.34 * buf[i - d2] if i >= d2 else 0.0)
            out[i] += 0.36 * e
        save_wav_float(os.path.join(SOUNDS_DIR, "chants", f"{cname}.wav"), out)

    # Upgraded Fenerbahce Goal Anthem (Energetic Brass Drop + "FENERBAHCE GOOOOL!" cheer)
    v_goal = await tts_float("Fenerbahçe! Goooool! Sarı Lacivert!", "tr-TR-AhmetNeural", "+10%", "+6Hz")
    gdur = 10.5
    gbuf = [0.0] * int(gdur * SR)
    bpm = 136.0
    beat_t = 60.0 / bpm
    t = 0.0
    b_i = 0
    while t < gdur - 0.3:
        i0 = int(t * SR)
        ph = 0.0
        for k in range(int(0.22 * SR)):
            if i0 + k >= len(gbuf):
                break
            tk = k / SR
            f = 140.0 * math.exp(-tk * 20.0) + 48.0
            ph += 2.0 * math.pi * f / SR
            gbuf[i0 + k] += 0.55 * math.exp(-tk * 11.0) * math.sin(ph)
            if b_i % 2 == 1 and k < int(0.11 * SR):
                gbuf[i0 + k] += 0.24 * math.exp(-tk * 22.0) * rng.uniform(-1.0, 1.0)
        t += beat_t
        b_i += 1

    melody = [
        (0.0, 0.38, 69), (0.40, 0.20, 69), (0.62, 0.35, 72), (1.00, 0.35, 71), (1.38, 0.55, 69),
        (2.05, 0.35, 67), (2.42, 0.35, 69), (2.80, 0.75, 72),
        (3.75, 0.35, 74), (4.15, 0.35, 72), (4.55, 0.35, 71), (4.95, 0.85, 69),
        (6.00, 0.38, 69), (6.40, 0.20, 69), (6.62, 0.35, 72), (7.00, 0.35, 74), (7.38, 0.90, 76),
        (8.40, 1.30, 72),
    ]
    for t0, nd, midi in melody:
        freq = 440.0 * (2.0 ** ((midi - 69.0) / 12.0))
        i0 = int(t0 * SR)
        n = int(nd * SR)
        for k in range(n):
            if i0 + k >= len(gbuf):
                break
            tk = k / SR
            env = min(1.0, k / max(1, int(0.02 * SR))) * min(1.0, (n - k) / max(1, int(0.05 * SR)))
            p1 = 2.0 * math.pi * freq * tk
            p2 = 2.0 * math.pi * (freq * 1.004) * tk
            gbuf[i0 + k] += 0.34 * env * (0.55 * math.sin(p1) + 0.3 * math.sin(2 * p1) + 0.18 * math.sin(3 * p1) + 0.3 * math.sin(p2))

    # Layer crowd cheer roar + club vocal inside goal music
    b0 = b1 = 0.0
    for i in range(len(gbuf)):
        w = rng.uniform(-1.0, 1.0)
        b0 = 0.995 * b0 + w * 0.07
        b1 = 0.980 * b1 + w * 0.16
        gbuf[i] += (b0 * 1.3 + b1 * 0.7) * 0.28
    for rep_t in (1.2, 5.4):
        s_i = int(rep_t * SR)
        for k, val in enumerate(v_goal):
            if s_i + k < len(gbuf):
                gbuf[s_i + k] += val * 0.26
    d1, d2 = int(0.11 * SR), int(0.21 * SR)
    gout = gbuf[:]
    for i in range(len(gbuf)):
        gout[i] += 0.30 * ((0.55 * gbuf[i - d1] if i >= d1 else 0.0) + (0.35 * gbuf[i - d2] if i >= d2 else 0.0))
    save_wav_float(os.path.join(SOUNDS_DIR, "goal_music", "goal_fenerbahce.wav"), gout)
    print("Generated Fenerbahce stadium chants & goal music!")


# ---------------------------------------------------------------------------
# PES 2013 settings.exe Controller Diagram & Icon Bitmaps
# ---------------------------------------------------------------------------
def build_controller_diagram_and_icons() -> None:
    os.makedirs(CONFIG_UI_DIR, exist_ok=True)
    # 1. Center white Xbox 360 style controller illustration (280x285 BMP, pure white bg)
    w, h = 280, 285
    img = Image.new("RGB", (w, h), (255, 255, 255))
    d = ImageDraw.Draw(img)

    # Triggers & Bumpers (top)
    d.rounded_rectangle((42, 42, 92, 68), radius=8, fill=(210, 214, 220), outline=(140, 146, 155), width=2)
    d.rounded_rectangle((188, 42, 238, 68), radius=8, fill=(210, 214, 220), outline=(140, 146, 155), width=2)

    # Handles (left & right swept grips)
    d.polygon([(38, 86), (86, 62), (194, 62), (242, 86), (264, 196), (228, 224), (190, 174), (90, 174), (52, 224), (16, 196)], fill=(238, 241, 245), outline=(156, 162, 172))
    d.ellipse((14, 142, 74, 228), fill=(238, 241, 245), outline=(156, 162, 172), width=2)
    d.ellipse((206, 142, 266, 228), fill=(238, 241, 245), outline=(156, 162, 172), width=2)
    d.rounded_rectangle((46, 60, 234, 178), radius=24, fill=(244, 246, 249), outline=(170, 176, 186), width=2)

    # Glowing Xbox Guide Center Button
    d.ellipse((124, 82, 156, 114), fill=(200, 206, 214), outline=(130, 138, 148), width=2)
    d.ellipse((128, 86, 152, 110), fill=(176, 235, 86), outline=(112, 175, 42), width=2)
    d.line((133, 91, 147, 105), fill=(255, 255, 255), width=2)
    d.line((147, 91, 133, 105), fill=(255, 255, 255), width=2)

    # Back & Start small buttons
    d.ellipse((98, 94, 112, 108), fill=(215, 220, 226), outline=(135, 140, 150), width=1)
    d.ellipse((168, 94, 182, 108), fill=(215, 220, 226), outline=(135, 140, 150), width=1)

    # Left Thumbstick (top-left, dark grey)
    d.ellipse((46, 86, 88, 128), fill=(96, 102, 110), outline=(62, 68, 74), width=2)
    d.ellipse((53, 93, 81, 121), fill=(72, 78, 86), outline=(48, 52, 58), width=1)

    # D-Pad (lower-left center)
    d.ellipse((86, 132, 124, 170), fill=(195, 200, 206), outline=(140, 146, 154), width=1)
    d.rectangle((100, 137, 110, 165), fill=(84, 90, 96))
    d.rectangle((91, 146, 119, 156), fill=(84, 90, 96))

    # Right Thumbstick (lower-right center)
    d.ellipse((150, 130, 192, 172), fill=(96, 102, 110), outline=(62, 68, 74), width=2)
    d.ellipse((157, 137, 185, 165), fill=(72, 78, 86), outline=(48, 52, 58), width=1)

    # Y, X, A, B colored face buttons
    buttons = [
        (210, 82, (242, 196, 28), (186, 140, 10), "Y"),
        (192, 100, (34, 128, 226), (18, 84, 168), "X"),
        (210, 118, (64, 178, 64), (34, 126, 34), "A"),
        (228, 100, (220, 48, 48), (156, 24, 24), "B"),
    ]
    try:
        bfont = ImageFont.truetype("arialbd.ttf", 12)
        sfont = ImageFont.truetype("arialbd.ttf", 10)
    except Exception:
        bfont = ImageFont.load_default()
        sfont = bfont

    for cx, cy, col, bcol, lbl in buttons:
        d.ellipse((cx - 10, cy - 10, cx + 10, cy + 10), fill=col, outline=bcol, width=2)
        d.text((cx - 4, cy - 7), lbl, fill=(255, 255, 255), font=bfont)

    img.save(os.path.join(CONFIG_UI_DIR, "controller_xbox.bmp"), "BMP")

    # 2. 20x20 Square Icon Badges matching PES 2013 settings.exe left/right columns
    def mk_icon(fname: str, draw_fn) -> None:
        ic = Image.new("RGB", (20, 20), (240, 240, 240))
        idraw = ImageDraw.Draw(ic)
        draw_fn(idraw)
        ic.save(os.path.join(CONFIG_UI_DIR, fname), "BMP")

    # Black badge for LT/LB/RT/RB/L/R/Start/Back
    def dark_badge(idraw, label: str, accent_dir: str = ""):
        idraw.rounded_rectangle((1, 1, 18, 18), radius=3, fill=(26, 28, 32), outline=(80, 84, 92))
        idraw.text((3 if len(label) > 1 else 6, 4), label, fill=(242, 244, 248), font=sfont)
        if accent_dir == "up":
            idraw.polygon([(10, 0), (6, 4), (14, 4)], fill=(255, 200, 30))
        elif accent_dir == "down":
            idraw.polygon([(10, 19), (6, 15), (14, 15)], fill=(255, 200, 30))
        elif accent_dir == "left":
            idraw.polygon([(0, 10), (4, 6), (4, 14)], fill=(255, 200, 30))
        elif accent_dir == "right":
            idraw.polygon([(19, 10), (15, 6), (15, 14)], fill=(255, 200, 30))

    for nm, lbl, dir_a in [
        ("lt", "LT", ""), ("lb", "LB", ""), ("rt", "RT", ""), ("rb", "RB", ""),
        ("ls_u", "L", "up"), ("ls_l", "L", "left"), ("ls_d", "L", "down"), ("ls_r", "L", "right"),
        ("rs_u", "R", "up"), ("rs_l", "R", "left"), ("rs_d", "R", "down"), ("rs_r", "R", "right"),
        ("ls_c", "L", ""), ("rs_c", "R", ""), ("back", "<", ""), ("start", ">", ""),
    ]:
        mk_icon(f"icon_{nm}.bmp", lambda idr, l=lbl, da=dir_a: dark_badge(idr, l, da))

    # Colored Y/X/A/B badges
    for nm, bg, lbl in [
        ("y", (236, 186, 22), "Y"),
        ("x", (34, 124, 220), "X"),
        ("a", (54, 168, 58), "A"),
        ("b", (214, 44, 44), "B"),
    ]:
        mk_icon(f"icon_{nm}.bmp", lambda idr, c=bg, l=lbl: (
            idr.rounded_rectangle((1, 1, 18, 18), radius=4, fill=(22, 24, 28)),
            idr.ellipse((3, 3, 16, 16), fill=c),
            idr.text((6, 4), l, fill=(255, 255, 255), font=sfont),
        ))

    # D-Pad badges
    for nm, hl in [("dp_u", (8, 2, 12, 8)), ("dp_d", (8, 12, 12, 18)), ("dp_l", (2, 8, 8, 12)), ("dp_r", (12, 8, 18, 12))]:
        mk_icon(f"icon_{nm}.bmp", lambda idr, box=hl: (
            idr.ellipse((1, 1, 18, 18), fill=(36, 40, 44)),
            idr.rectangle((8, 3, 12, 17), fill=(96, 102, 108)),
            idr.rectangle((3, 8, 17, 12), fill=(96, 102, 108)),
            idr.rectangle(box, fill=(240, 245, 255)),
        ))

    print(f"Generated controller diagram + 24 button icons in {CONFIG_UI_DIR}")


def main() -> None:
    asyncio.run(generate_fb_commentary_and_voices())
    build_controller_diagram_and_icons()


if __name__ == "__main__":
    main()
