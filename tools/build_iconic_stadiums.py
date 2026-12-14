#!/usr/bin/env python3
"""
Generate 12 new iconic club stadium texture themes under:
  data/media/objects/stadiums/themes/<slug>/{floor01wall,floor02wall,adboard,apron}.ktx2
and high-resolution 512x168 stadium selector preview cards:
  data/media/menu/pes13/stadium_0.ktx2 .. stadium_17.ktx2
"""

from __future__ import annotations

import math
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from PIL import Image, ImageDraw, ImageFont

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
THEMES_DIR = ROOT / "data" / "media" / "objects" / "stadiums" / "themes"
PES13_MENU_DIR = ROOT / "data" / "media" / "menu" / "pes13"

sys.path.insert(0, str(TOOLS_DIR))
import convert_all_images_to_ktx2 as ktx2conv  # noqa: E402

# 18 Stadiums matching C++ Match::ApplyStadiumTheme & MatchOptionsPage indices 0..17
STADIUMS: List[Tuple[int, str, str, str, Tuple[int, int, int], Tuple[int, int, int], Tuple[int, int, int], str]] = [
    (0, "ataturk", "Atatürk Olimpiyat", "TÜRKIYE NATIONAL ARENA", (200, 18, 32), (242, 245, 250), (34, 42, 54), "OLYMPIC TRACK • ISTANBUL"),
    (1, "kadikoy", "Ülker Stadyumu (Fenerbahçe)", "FENERBAHÇE • KADIKÖY", (12, 34, 108), (244, 210, 14), (24, 34, 62), "ŞÜKRÜ SARACOĞLU • ISTANBUL"),
    (2, "aslantepe", "RAMS Park (Galatasaray)", "GALATASARAY • ASLANTEPE", (166, 16, 28), (244, 178, 12), (48, 14, 20), "ALI SAMI YEN SPOR KOMPLEKSİ"),
    (3, "tupras", "Tüpraş Stadyumu", "BEŞİKTAŞ JK • DOLMABAHÇE", (18, 20, 24), (244, 246, 250), (38, 42, 48), "KARA KARTAL ARENA • ISTANBUL"),
    (4, "paparapark", "Papara Park", "TRABZONSPOR • AKYAZI", (118, 22, 52), (56, 174, 232), (32, 20, 36), "BORDO MAVİ KALE • TRABZON"),
    (5, "bernabeu", "Santiago Bernabéu", "REAL MADRID CF • CHAMARTÍN", (240, 244, 252), (218, 176, 48), (18, 32, 72), "LOS BLANCOS • MADRID"),
    (6, "campnou", "Spotify Camp Nou", "FC BARCELONA • BLAUGRANA", (14, 64, 148), (176, 18, 52), (18, 28, 62), "MÉS QUE UN CLUB • BARCELONA"),
    (7, "metropolitano", "Riyadh Air Metropolitano", "ATLÉTICO DE MADRID", (198, 22, 34), (244, 246, 250), (22, 44, 108), "ROJIBLANCO ARENA • MADRID"),
    (8, "oldtrafford", "Old Trafford", "MANCHESTER UNITED • STRETFORD END", (206, 18, 28), (244, 246, 250), (24, 24, 28), "THEATRE OF DREAMS • MANCHESTER"),
    (9, "anfield", "Anfield", "LIVERPOOL FC • THE KOP", (204, 16, 34), (244, 246, 250), (14, 128, 106), "YOU'LL NEVER WALK ALONE • LIVERPOOL"),
    (10, "etihad", "Etihad Stadium", "MANCHESTER CITY FC", (102, 184, 240), (242, 246, 252), (24, 46, 86), "CITYZENS ARENA • MANCHESTER"),
    (11, "emirates", "Emirates Stadium", "ARSENAL FC • NORTH LONDON", (222, 16, 26), (244, 246, 250), (28, 34, 52), "THE GUNNERS • ASHURBURTON GROVE"),
    (12, "allianz", "Allianz Arena", "FC BAYERN MÜNCHEN • FRÖTTMANING", (214, 14, 38), (244, 246, 250), (20, 44, 96), "MIA SAN MIA • MUNICH"),
    (13, "signaliduna", "Signal Iduna Park", "BORUSSIA DORTMUND • GELBE WAND", (248, 214, 12), (16, 18, 22), (32, 34, 38), "WESTFALENSTADION • DORTMUND"),
    (14, "sansiro", "San Siro / Giuseppe Meazza", "INTER & AC MILAN • MILANO", (16, 62, 152), (196, 18, 30), (18, 20, 26), "LA SCALA DEL CALCIO • MILAN"),
    (15, "parcdesprinces", "Parc des Princes", "PARIS SAINT-GERMAIN • PARIS", (14, 36, 86), (218, 24, 40), (244, 246, 250), "ICI C'EST PARIS • BOULOGNE"),
    (16, "champions", "Champions Arena", "EUROPEAN CHAMPIONS ARENA", (16, 46, 118), (0, 198, 255), (245, 200, 62), "EUROPEAN ELITE FINAL NIGHTS"),
    (17, "training", "Antrenman Sahası", "TRAINING ACADEMY PITCH", (24, 138, 66), (244, 246, 250), (24, 38, 52), "OPEN TRAINING & PRACTICE PITCH"),
]


def load_font(size: int) -> ImageFont.FreeTypeFont:
    candidates = [
        ROOT / "data" / "media" / "fonts" / "alegreya" / "AlegreyaSansSC-ExtraBold.ttf",
        Path("C:/Windows/Fonts/segoeuib.ttf"),
        Path("C:/Windows/Fonts/arialbd.ttf"),
    ]
    for p in candidates:
        if p.exists():
            try:
                return ImageFont.truetype(str(p), size)
            except Exception:
                pass
    return ImageFont.load_default()


def save_ktx2_rgb(im: Image.Image, out_path: Path) -> None:
    rgb = im.convert("RGB")
    channels, levels = ktx2conv.make_mip_chain(rgb)
    blob = ktx2conv.encode_ktx2(channels, levels)
    ktx2conv.verify_ktx2_bytes(blob, levels[0][0], levels[0][1], channels)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_path.with_suffix(".ktx2.tmp")
    tmp.write_bytes(blob)
    tmp.replace(out_path)


def make_floor_wall(w: int, h: int, c1, c2, dark, title_txt: str, sub_txt: str, tiers: int = 2) -> Image.Image:
    im = Image.new("RGB", (w, h), dark)
    d = ImageDraw.Draw(im)
    # Concrete tier bands + club colored acoustic panels & LED fascia trim
    for y in range(h):
        t = y / max(1, h - 1)
        shade = 0.72 + 0.28 * math.sin(t * math.pi)
        col = tuple(max(0, min(255, int(c * shade))) for c in dark)
        d.line([(0, y), (w, y)], fill=col)

    stripe_h = max(12, h // (4 * tiers))
    d.rectangle([0, 0, w, stripe_h], fill=c1)
    d.rectangle([0, stripe_h, w, stripe_h + 5], fill=c2)
    d.rectangle([0, h - stripe_h - 4, w, h], fill=c1)
    d.rectangle([0, h - stripe_h - 8, w, h - stripe_h - 4], fill=c2)

    # Vertical architectural ribs
    for x in range(0, w, 64):
        d.rectangle([x, stripe_h + 6, x + 5, h - stripe_h - 9], fill=(28, 32, 42))

    # Club stadium banner lettering across mid fascia
    fnt = load_font(max(16, h // 6))
    text = f"  {title_txt}   •   {sub_txt}  "
    d.text((22, h // 2 - (h // 10)), text, fill=(246, 248, 252), font=fnt)
    return im


def make_adboard(w: int, h: int, c1, c2, title_txt: str, sub_txt: str) -> Image.Image:
    im = Image.new("RGB", (w, h), c1)
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w // 2, h], fill=c1)
    d.rectangle([w // 2, 0, w, h], fill=c2)
    d.rectangle([0, 0, w, 4], fill=(240, 245, 255))
    d.rectangle([0, h - 4, w, h], fill=(16, 18, 22))
    fnt = load_font(22)
    lum1 = 0.299 * c1[0] + 0.587 * c1[1] + 0.114 * c1[2]
    lum2 = 0.299 * c2[0] + 0.587 * c2[1] + 0.114 * c2[2]
    tc1 = (16, 20, 28) if lum1 > 165 else (246, 250, 255)
    tc2 = (16, 20, 28) if lum2 > 165 else (246, 250, 255)
    d.text((16, 18), title_txt[:22], fill=tc1, font=fnt)
    d.text((w // 2 + 16, 18), sub_txt[:22], fill=tc2, font=fnt)
    return im


def make_apron(w: int, h: int, c1, c2, dark) -> Image.Image:
    im = Image.new("RGB", (w, h), dark)
    d = ImageDraw.Draw(im)
    # Synthetic track / turf surround with subtle club border line
    for y in range(h):
        for x in range(0, w, 4):
            n = ((x * 17 + y * 31) % 11) - 5
            col = tuple(max(0, min(255, c + n)) for c in dark)
            d.line([(x, y), (x + 3, y)], fill=col)
    d.rectangle([0, 0, w, 10], fill=c1)
    d.rectangle([0, 10, w, 14], fill=c2)
    d.rectangle([0, h - 14, w, h - 10], fill=c2)
    d.rectangle([0, h - 10, w, h], fill=c1)
    return im


def make_preview_card(title: str, banner: str, subtitle: str, c1, c2, dark) -> Image.Image:
    W, H = 512, 168
    im = Image.new("RGB", (W, H), (10, 16, 28))
    d = ImageDraw.Draw(im)

    # Night sky gradient + club floodlight glow
    for y in range(H):
        t = y / (H - 1)
        r = int(10 + c1[0] * 0.22 * (1.0 - t) + dark[0] * 0.25)
        g = int(16 + c1[1] * 0.22 * (1.0 - t) + dark[1] * 0.25)
        b = int(32 + c1[2] * 0.22 * (1.0 - t) + dark[2] * 0.25)
        d.line([(0, y), (W, y)], fill=(min(255, r), min(255, g), min(255, b)))

    # Bowl tiers silhouettes + LED club bands
    d.polygon([(0, 44), (110, 26), (402, 26), (W, 44), (W, 118), (0, 118)], fill=(20, 26, 38))
    d.rectangle([20, 56, W - 20, 62], fill=c1)
    d.rectangle([20, 62, W - 20, 65], fill=c2)
    d.rectangle([10, 96, W - 10, 102], fill=c1)
    d.rectangle([10, 102, W - 10, 105], fill=c2)

    # Pitch stripes at bottom
    for sx in range(0, W, 32):
        stripe = (32, 126, 54) if (sx // 32) % 2 == 0 else (26, 108, 46)
        d.rectangle([sx, 112, sx + 32, H], fill=stripe)
    d.line([(0, 116), (W, 116)], fill=(228, 240, 228), width=2)
    d.line([(W // 2, 116), (W // 2, H)], fill=(228, 240, 228), width=2)
    d.ellipse([W // 2 - 40, 124, W // 2 + 40, 164], outline=(228, 240, 228), width=2)

    # Stadium lights
    for lx in (56, 165, 347, 456):
        d.ellipse([lx - 18, 8, lx + 18, 26], fill=(210, 232, 255))
        d.ellipse([lx - 8, 12, lx + 8, 22], fill=(255, 255, 255))

    # Crisp glass dark banner for title text
    d.rectangle([18, 70, W - 18, 114], fill=(10, 16, 28))
    d.rectangle([18, 70, 25, 114], fill=c1)
    d.rectangle([W - 25, 70, W - 18, 114], fill=c2)

    f_title = load_font(22)
    f_sub = load_font(13)
    d.text((36, 73), title.upper(), fill=(255, 255, 255), font=f_title)
    d.text((36, 97), f"{banner}  |  {subtitle}", fill=(168, 220, 255), font=f_sub)
    return im


def main() -> int:
    # Preserve existing photographic previews for indices 0,1,2 and relocate champions(3)->16, training(5)->17 if present
    backups: Dict[int, Path] = {}
    for src_idx, dst_idx in [(0, 0), (1, 1), (2, 2), (3, 16), (5, 17)]:
        p = PES13_MENU_DIR / f"stadium_{src_idx}.ktx2"
        if p.exists():
            tmp = PES13_MENU_DIR / f"_bak_stadium_{dst_idx}.ktx2"
            shutil.copy2(p, tmp)
            backups[dst_idx] = tmp

    for idx, slug, title, banner, c1, c2, dark, sub in STADIUMS:
        if idx >= 3 and idx <= 15:
            tdir = THEMES_DIR / slug
            tdir.mkdir(parents=True, exist_ok=True)
            save_ktx2_rgb(make_floor_wall(512, 128, c1, c2, dark, banner, sub, tiers=1), tdir / "floor01wall.ktx2")
            save_ktx2_rgb(make_floor_wall(512, 256, c1, c2, dark, title, sub, tiers=2), tdir / "floor02wall.ktx2")
            save_ktx2_rgb(make_adboard(512, 64, c1, c2, banner, sub), tdir / "adboard.ktx2")
            save_ktx2_rgb(make_apron(256, 256, c1, c2, dark), tdir / "apron.ktx2")

        out_card = PES13_MENU_DIR / f"stadium_{idx}.ktx2"
        if idx in backups and backups[idx].exists():
            backups[idx].replace(out_card)
        else:
            save_ktx2_rgb(make_preview_card(title, banner, sub, c1, c2, dark), out_card)

    print(f"[stadiums] Generated 13 iconic club themes under {THEMES_DIR} and 18 stadium preview cards under {PES13_MENU_DIR}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
