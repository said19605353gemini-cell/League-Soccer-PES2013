#!/usr/bin/env python3
"""Generate PES 2013 themed menu, scoreboard, TV badge, and night stadium background."""

from __future__ import annotations

import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont


def load_font(font_path: Path, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(font_path), size)


def draw_centered_text(
    draw: ImageDraw.ImageDraw,
    xy: tuple[float, float],
    text: str,
    font: ImageFont.FreeTypeFont,
    fill: tuple[int, ...],
    shadow: tuple[int, ...] | None = None,
    shadow_offset: tuple[int, int] = (2, 2),
) -> None:
    bbox = draw.textbbox((0, 0), text, font=font)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    x = xy[0] - tw / 2.0 - bbox[0]
    y = xy[1] - th / 2.0 - bbox[1]
    if shadow is not None:
        draw.text((x + shadow_offset[0], y + shadow_offset[1]), text, font=font, fill=shadow)
    draw.text((x, y), text, font=font, fill=fill)


def generate_title_logo(out_path: Path, font_black: Path, font_bold: Path) -> None:
    w, h = 512, 180
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    # Angled obsidian metallic backing plate with electric cyan and gold accents
    plate = [(26, 16), (496, 16), (476, 164), (10, 164)]
    for row in range(16, 165):
        t = (row - 16) / 148.0
        r = int(18 * (1 - t) + 7 * t)
        g = int(34 * (1 - t) + 14 * t)
        b = int(66 * (1 - t) + 30 * t)
        lx = int(26 - (row - 16) * (16 / 148.0))
        rx = int(496 - (row - 16) * (20 / 148.0))
        draw.line([(lx, row), (rx, row)], fill=(r, g, b, 232))

    draw.polygon(plate, outline=(0, 198, 255, 255), width=3)
    draw.line([(26, 20), (493, 20)], fill=(120, 230, 255, 210), width=2)
    draw.line([(24, 122), (478, 122)], fill=(255, 196, 0, 240), width=3)
    draw.line([(24, 126), (478, 126)], fill=(0, 198, 255, 220), width=2)

    # Diagonal PES 2013 cyan swoosh accent on left
    draw.polygon([(14, 164), (30, 16), (46, 16), (30, 164)], fill=(0, 198, 255, 225))
    draw.polygon([(48, 164), (64, 16), (70, 16), (54, 164)], fill=(255, 196, 0, 220))

    # Glow layer behind main title
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(glow)
    f_main = load_font(font_black, 84)
    draw_centered_text(gdraw, (268, 66), "PES 2013", f_main, (0, 198, 255, 140))
    glow = glow.filter(ImageFilter.GaussianBlur(6))
    img = Image.alpha_composite(img, glow)

    draw = ImageDraw.Draw(img)
    draw_centered_text(
        draw,
        (268, 66),
        "PES 2013",
        f_main,
        (248, 252, 255, 255),
        shadow=(5, 10, 22, 240),
        shadow_offset=(3, 4),
    )

    f_sub = load_font(font_bold, 22)
    draw_centered_text(
        draw,
        (264, 144),
        "PRO EVOLUTION SOCCER  •  2026/27",
        f_sub,
        (255, 210, 60, 255),
        shadow=(4, 8, 16, 230),
        shadow_offset=(1, 2),
    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")


def generate_scoreboard(out_path: Path) -> None:
    w, h = 1024, 64
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    # Chamfered broadcast bar
    for row in range(2, h - 2):
        t = (row - 2) / float(h - 5)
        r = int(20 * (1 - t) + 9 * t)
        g = int(34 * (1 - t) + 16 * t)
        b = int(62 * (1 - t) + 32 * t)
        inset = max(0, int((row - h * 0.55) * 0.9)) if row > h * 0.55 else 0
        draw.line([(4 + inset, row), (w - 5 - inset, row)], fill=(r, g, b, 232))

    # Central score plate (aligns with 44%..56% in scoreboard.cpp)
    sx0, sx1 = int(w * 0.435), int(w * 0.565)
    for row in range(3, h - 3):
        t = (row - 3) / float(h - 7)
        r = int(0 * (1 - t) + 6 * t)
        g = int(115 * (1 - t) + 56 * t)
        b = int(175 * (1 - t) + 102 * t)
        draw.line([(sx0, row), (sx1, row)], fill=(r, g, b, 244))

    # Top and bottom cyan trim + dividers
    draw.line([(4, 2), (w - 5, 2)], fill=(0, 205, 255, 255), width=2)
    draw.line([(24, h - 3), (w - 25, h - 3)], fill=(0, 175, 235, 230), width=2)
    draw.line([(sx0, 4), (sx0, h - 5)], fill=(120, 230, 255, 220), width=2)
    draw.line([(sx1, 4), (sx1, h - 5)], fill=(120, 230, 255, 220), width=2)
    draw.line([(w // 2, 8), (w // 2, h - 9)], fill=(255, 205, 45, 220), width=2)

    # Subtle section separators (time | home | score | away | tv)
    for frac in (0.215, 0.85):
        x = int(w * frac)
        draw.line([(x, 8), (x, h - 9)], fill=(70, 115, 170, 180), width=2)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")


def generate_tvlogo(out_path: Path, font_black: Path, font_bold: Path) -> None:
    w, h = 256, 128
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    # Sleek broadcast pill
    draw.rounded_rectangle([8, 18, w - 8, h - 18], radius=14, fill=(10, 20, 40, 225), outline=(0, 198, 255, 255), width=3)
    draw.rounded_rectangle([14, 24, w - 14, 58], radius=8, fill=(22, 44, 84, 210))

    f_top = load_font(font_black, 36)
    f_bot = load_font(font_bold, 24)
    draw_centered_text(draw, (w * 0.5, 46), "PES 13", f_top, (248, 252, 255, 255), shadow=(0, 0, 0, 220))
    draw_centered_text(draw, (w * 0.5, 86), "LIVE HD", f_bot, (255, 200, 30, 255), shadow=(0, 0, 0, 220))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")


def generate_stadium_bg(out_path: Path) -> None:
    w, h = 1920, 1080
    img = Image.new("RGB", (w, h), (6, 12, 24))
    draw = ImageDraw.Draw(img, "RGBA")

    # Sky vertical gradient
    for y in range(h):
        t = y / float(h - 1)
        if t < 0.72:
            k = t / 0.72
            r = int(6 + 10 * k)
            g = int(14 + 26 * k)
            b = int(32 + 44 * k)
        else:
            k = (t - 0.72) / 0.28
            r = int(16 - 4 * k)
            g = int(40 + 18 * k)
            b = int(76 - 30 * k)
        draw.line([(0, y), (w, y)], fill=(r, g, b, 255))

    # Stadium floodlight glows & PES 2013 diagonal beams
    overlay = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)
    lights = [(280, 150), (1640, 150), (620, 110), (1300, 110)]
    for lx, ly in lights:
        odraw.ellipse([lx - 260, ly - 180, lx + 260, ly + 180], fill=(70, 195, 255, 36))
        odraw.ellipse([lx - 110, ly - 80, lx + 110, ly + 80], fill=(205, 245, 255, 72))

    # Diagonal PES 2013 signature cyan/blue streaks
    odraw.polygon([(0, 1080), (420, 0), (540, 0), (120, 1080)], fill=(0, 185, 255, 28))
    odraw.polygon([(640, 1080), (1080, 0), (1180, 0), (740, 1080)], fill=(0, 140, 235, 22))
    odraw.polygon([(1280, 1080), (1740, 0), (1860, 0), (1400, 1080)], fill=(0, 198, 255, 26))

    # Subtle stadium bowl arc + turf glow
    odraw.ellipse([180, 740, 1740, 1280], fill=(20, 110, 62, 55))
    odraw.arc([120, 420, 1800, 980], start=180, end=360, fill=(45, 130, 210, 55), width=6)
    odraw.arc([220, 480, 1700, 960], start=180, end=360, fill=(0, 198, 255, 40), width=3)

    overlay = overlay.filter(ImageFilter.GaussianBlur(18))
    img = Image.alpha_composite(img.convert("RGBA"), overlay)

    # Crisp subtle PES 2013 geometric grid / horizon accent lines
    fdraw = ImageDraw.Draw(img)
    for y in (770, 774):
        fdraw.line([(0, y), (w, y)], fill=(0, 198, 255, 42), width=1)
    # Dark radial/edge vignette for strong menu legibility
    vig = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    vdraw = ImageDraw.Draw(vig)
    vdraw.rectangle([0, 0, 780, h], fill=(4, 8, 18, 95))
    vdraw.rectangle([0, 0, w, 120], fill=(4, 8, 18, 110))
    vdraw.rectangle([0, h - 140, w, h], fill=(4, 8, 18, 130))
    vig = vig.filter(ImageFilter.GaussianBlur(24))
    img = Image.alpha_composite(img, vig).convert("RGB")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG", optimize=True)


def main() -> None:
    repo = Path(__file__).resolve().parent.parent
    font_black = repo / "data" / "media" / "fonts" / "alegreya" / "AlegreyaSansSC-Black.ttf"
    font_bold = repo / "data" / "media" / "fonts" / "alegreya" / "AlegreyaSans-ExtraBold.ttf"

    generate_title_logo(repo / "data" / "media" / "menu" / "main" / "title01.png", font_black, font_bold)
    generate_scoreboard(repo / "data" / "media" / "menu" / "scoreboard_bg.png")
    generate_tvlogo(repo / "data" / "media" / "menu" / "tvlogo.png", font_black, font_bold)
    generate_stadium_bg(repo / "data" / "media" / "menu" / "backgrounds" / "stadium01.png")
    print("Generated PES 2013 title, scoreboard, tvlogo, and stadium background.")


if __name__ == "__main__":
    main()
