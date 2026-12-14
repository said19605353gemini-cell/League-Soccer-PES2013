#!/usr/bin/env python3
"""
Upgrades 3D match visuals and MatchOptions modal artwork:
1. Detailed, supersampled stadium crowd textures (crowd01.png & crowd01_normal.png, 512x128 RGBA)
2. Sleek LED perimeter adboards (memes/*.png 1024x64 + stadiums/*/adboard.png 512x64)
3. 6 Architectural 3D-perspective Stadium preview cards (stadium_0..5.jpg) & ball_banner.png
"""
import math
import os
import random
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
MEDIA = os.path.join(ROOT, "data", "media")


def load_font(size):
    candidates = [
        r"C:\Windows\Fonts\segoeuib.ttf",
        r"C:\Windows\Fonts\calibrib.ttf",
        r"C:\Windows\Fonts\arialbd.ttf",
        os.path.join(MEDIA, "fonts", "LiberationSans-Regular.ttf"),
    ]
    for path in candidates:
        if os.path.exists(path):
            try:
                return ImageFont.truetype(path, size)
            except Exception:
                pass
    return ImageFont.load_default()


def build_crowd_textures():
    # Render 2x supersampled (1024x256) and downscale with LANCZOS to crisp 512x128 RGBA
    SW, SH = 1024, 256
    W, H = 512, 128
    diffuse = Image.new("RGBA", (SW, SH), (0, 0, 0, 0))
    normal = Image.new("RGB", (SW, SH), (128, 128, 255))
    ddraw = ImageDraw.Draw(diffuse)
    ndraw = ImageDraw.Draw(normal)

    # Dark stadium seat & aisle backing behind seated/standing rows
    for y in range(122, SH):
        t = (y - 122) / float(SH - 122)
        v = int(26 + 22 * (1.0 - t))
        ddraw.line([(0, y), (SW - 1, y)], fill=(v, v + 3, v + 8, 255))
    ddraw.line([(0, 124), (SW - 1, 124)], fill=(78, 84, 96, 235), width=3)

    rng = random.Random(2026)
    jersey_palette = [
        (36, 92, 198),   # Royal blue
        (228, 232, 238), # White
        (206, 36, 44),   # Crimson
        (242, 198, 28),  # Canary yellow
        (22, 34, 68),    # Dark navy
        (38, 42, 48),    # Charcoal
        (32, 138, 96),   # Emerald accent
        (178, 30, 56),   # Maroon
    ]
    skin_palette = [
        (232, 188, 154),
        (212, 162, 126),
        (172, 122, 88),
        (122, 78, 54),
        (242, 204, 174),
    ]
    hair_palette = [
        (26, 20, 18),
        (68, 46, 32),
        (148, 110, 62),
        (40, 34, 30),
        (108, 108, 114),
    ]

    num_fans = 12
    slot_w = SW / float(num_fans)
    for i in range(num_fans):
        cx = int(round((i + 0.5) * slot_w + rng.uniform(-5.0, 5.0)))
        h_shift = rng.randint(-12, 14)
        top_y = 44 + h_shift
        bw = rng.randint(72, 86)
        jersey = jersey_palette[(i * 3 + rng.randint(0, 2)) % len(jersey_palette)]
        jersey_dark = tuple(max(10, int(c * 0.62)) for c in jersey)
        jersey_hi = tuple(min(255, int(c * 1.16)) for c in jersey)
        skin = skin_palette[(i * 2 + rng.randint(0, 2)) % len(skin_palette)]
        skin_shade = tuple(max(10, int(c * 0.72)) for c in skin)
        hair = hair_palette[(i + rng.randint(0, 3)) % len(hair_palette)]

        shoulder_y = top_y + 62
        # Rounded shoulder cap + contoured torso
        ddraw.ellipse([cx - bw // 2, shoulder_y - 10, cx + bw // 2, shoulder_y + 38],
                      fill=jersey + (255,))
        ddraw.rectangle([cx - bw // 2, shoulder_y + 12, cx + bw // 2, SH - 1],
                        fill=jersey + (255,))
        # Left shaded sleeve/side + right key-lit chest
        ddraw.polygon(
            [(cx - bw // 2, shoulder_y + 10), (cx - bw // 2 + 16, shoulder_y),
             (cx - bw // 2 + 18, SH - 1), (cx - bw // 2, SH - 1)],
            fill=jersey_dark + (255,),
        )
        ddraw.ellipse([cx - 8, shoulder_y + 6, cx + bw // 3, shoulder_y + 72],
                      fill=jersey_hi + (255,))

        # Raised cheering arm on select fans
        if i % 5 == 2:
            ddraw.polygon(
                [(cx - bw // 2 - 6, shoulder_y + 14), (cx - bw // 2 - 14, top_y + 22),
                 (cx - bw // 2 + 2, top_y + 20), (cx - bw // 2 + 10, shoulder_y + 14)],
                fill=jersey_dark + (255,),
            )
            ddraw.ellipse([cx - bw // 2 - 16, top_y + 6, cx - bw // 2 + 3, top_y + 26],
                          fill=skin + (255,))

        # Scarf or striped shirt detail
        if i % 2 == 0:
            accent = (245, 210, 42) if i % 4 == 0 else (238, 242, 248)
            ddraw.polygon(
                [(cx - 16, shoulder_y - 4), (cx + 16, shoulder_y - 4),
                 (cx + 11, shoulder_y + 44), (cx - 11, shoulder_y + 44)],
                fill=accent + (255,),
            )

        # Neck + shadowed chin + anatomical oval head + textured hairline
        ddraw.rectangle([cx - 9, top_y + 38, cx + 9, shoulder_y + 6], fill=skin_shade + (255,))
        ddraw.ellipse([cx - 19, top_y + 6, cx + 19, top_y + 48], fill=skin + (255,))
        ddraw.chord([cx - 21, top_y + 2, cx + 21, top_y + 38], 185, 355, fill=hair + (255,))
        ddraw.rectangle([cx - 20, top_y + 14, cx - 14, top_y + 28], fill=hair + (255,))
        ddraw.rectangle([cx + 14, top_y + 14, cx + 20, top_y + 28], fill=hair + (255,))
        # Subtle jawline chin shadow instead of a horizontal brow bar
        ddraw.arc([cx - 17, top_y + 26, cx + 17, top_y + 47], 15, 165, fill=skin_shade + (160,), width=2)

        # Matching smooth normal map
        ndraw.ellipse([cx - 19, top_y + 6, cx + 19, top_y + 48], fill=(134, 152, 242))
        ndraw.ellipse([cx - bw // 2, shoulder_y - 8, cx + bw // 2, SH], fill=(128, 138, 232))

    out_diff = os.path.join(MEDIA, "textures", "stadium", "crowd01.png")
    out_norm = os.path.join(MEDIA, "textures", "stadium", "crowd01_normal.png")
    diffuse.resize((W, H), Image.LANCZOS).save(out_diff, "PNG", optimize=True)
    normal.resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(radius=0.8)).save(
        out_norm, "PNG", optimize=True
    )
    print(f"Crowd updated: {out_diff} ({(W, H)}), {out_norm} ({(W, H)})")


def draw_led_adboard(size, segments, bg_left, bg_right, accent):
    W, H = size
    im = Image.new("RGB", (W, H), bg_left)
    draw = ImageDraw.Draw(im)
    for x in range(W):
        t = x / float(max(1, W - 1))
        wave = 0.5 + 0.5 * math.sin(t * math.pi * 2.0)
        r = int(bg_left[0] * (1 - wave) + bg_right[0] * wave)
        g = int(bg_left[1] * (1 - wave) + bg_right[1] * wave)
        b = int(bg_left[2] * (1 - wave) + bg_right[2] * wave)
        draw.line([(x, 0), (x, H - 1)], fill=(r, g, b))

    # Diagonal light sweep
    for bx in range(40, W, 170):
        draw.polygon(
            [(bx, 4), (bx + 44, 4), (bx + 18, H - 5), (bx - 26, H - 5)],
            fill=tuple(min(255, int(c * 1.18)) for c in bg_right),
        )

    # Subtle LED diode scanlines UNDER the glowing text
    for y in range(4, H - 4, 3):
        draw.line(
            [(0, y), (W - 1, y)],
            fill=(max(0, bg_left[0] // 2), max(0, bg_left[1] // 2), max(0, bg_left[2] // 2)),
        )

    # Top and bottom slim glowing LED frame bars
    draw.rectangle([0, 0, W - 1, 3], fill=accent)
    draw.rectangle([0, H - 4, W - 1, H - 1], fill=(20, 14, 30))

    font = load_font(int(H * 0.56))
    n = len(segments)
    seg_w = W // n
    for i, txt in enumerate(segments):
        cx = i * seg_w + seg_w // 2
        cy = H // 2 - 1
        draw.text((cx + 2, cy + 2), txt, font=font, fill=(14, 8, 28), anchor="mm")
        draw.text((cx, cy), txt, font=font, fill=(252, 254, 255), anchor="mm")
        if i < n - 1:
            sep_x = (i + 1) * seg_w
            draw.rectangle([sep_x - 2, 10, sep_x + 2, H - 10], fill=accent)
    return im


def build_adboards():
    memes_dir = os.path.join(MEDIA, "textures", "adboards", "memes")
    designs = {
        "ad_grass.png": (
            ["PLAY CRAZY", "eFOOTBALL 26", "LEAGUE SOCCER"],
            (108, 18, 152),
            (196, 26, 174),
            (64, 232, 255),
        ),
        "ad_var.png": (
            ["AVRUPA ARENASI", "CHAMPIONS CUP", "PLAY FAIR"],
            (14, 38, 112),
            (26, 86, 188),
            (0, 212, 255),
        ),
        "ad_skill.png": (
            ["TRENDYOL SUPER LIG", "FUTBOLUN ZIRVESI", "2026-27 SEZONU"],
            (138, 16, 36),
            (196, 28, 48),
            (255, 206, 48),
        ),
        "ad_lag.png": (
            ["STADIUM LIVE", "LEAGUE SOCCER 26", "RESPECT THE GAME"],
            (18, 68, 76),
            (24, 128, 118),
            (130, 255, 160),
        ),
    }
    for fname, (segs, c1, c2, acc) in designs.items():
        im = draw_led_adboard((1024, 64), segs, c1, c2, acc)
        im.save(os.path.join(memes_dir, fname), "PNG", optimize=True)
        print(f"Adboard updated: {fname} ({im.size})")

    stadium_boards = {
        "ataturk": (["ATATURK ARENA", "TURKIYE CUP"], (140, 18, 34), (195, 28, 48), (255, 224, 96)),
        "kadikoy": (["KADIKOY STADI", "SARI LACIVERT"], (16, 34, 96), (26, 54, 146), (250, 208, 28)),
        "aslantepe": (["ASLANTEPE PARK", "ASLAN YUVASI"], (138, 18, 28), (196, 86, 16), (255, 208, 42)),
        "champions": (["eFOOTBALL 26", "PLAY CRAZY"], (108, 18, 152), (186, 28, 168), (0, 224, 255)),
    }
    for st, (segs, c1, c2, acc) in stadium_boards.items():
        st_path = os.path.join(MEDIA, "objects", "stadiums", st, "adboard.png")
        if os.path.exists(st_path):
            im = draw_led_adboard((512, 64), segs, c1, c2, acc)
            im.save(st_path, "PNG", optimize=True)
            print(f"Stadium adboard updated: {st}/adboard.png")


def build_menu_stadium_and_ball_previews():
    out_dir = os.path.join(MEDIA, "menu", "pes13")
    os.makedirs(out_dir, exist_ok=True)
    SW, SH = 1024, 336
    W, H = 512, 168

    themes = [
        ("stadium_0.jpg", (22, 34, 62), (76, 134, 210), (192, 34, 48), "ATATURK OLIMPIYAT"),
        ("stadium_1.jpg", (16, 28, 58), (44, 90, 168), (242, 198, 28), "KADIKOY STADYUMU"),
        ("stadium_2.jpg", (48, 20, 28), (168, 42, 54), (244, 168, 28), "ASLANTEPE ARENA"),
        ("stadium_3.jpg", (14, 30, 68), (52, 144, 232), (132, 236, 255), "CHAMPIONS ARENA"),
        ("stadium_4.jpg", (28, 46, 74), (88, 148, 208), (225, 235, 248), "KLASIK STADYUM"),
        ("stadium_5.jpg", (76, 142, 212), (156, 206, 246), (245, 250, 255), "ANTRENMAN SAHASI"),
    ]
    font_sm = load_font(30)
    rng = random.Random(77)

    for fname, sky_top, sky_bot, glow, label in themes:
        im = Image.new("RGB", (SW, SH), sky_top)
        dr = ImageDraw.Draw(im)
        for y in range(SH):
            t = y / float(SH - 1)
            r = int(sky_top[0] * (1 - t) + sky_bot[0] * t)
            g = int(sky_top[1] * (1 - t) + sky_bot[1] * t)
            b = int(sky_top[2] * (1 - t) + sky_bot[2] * t)
            dr.line([(0, y), (SW - 1, y)], fill=(r, g, b))

        # Perspective grandstand tiers & steel roof canopies
        dr.polygon([(0, 12), (340, 118), (684, 118), (SW, 12), (SW, 0), (0, 0)], fill=(26, 32, 42))
        dr.polygon([(0, 48), (345, 134), (679, 134), (SW, 48), (SW, 204), (0, 204)], fill=(20, 26, 36))
        # Structural steel trusses along canopy
        for tx in range(40, SW, 64):
            cx_top = tx
            cx_bot = 340 + (tx / float(SW)) * 344
            dr.line([(cx_top, 12), (cx_bot, 118)], fill=(48, 56, 72), width=3)

        # Tiered crowd confetti dots inside grandstands (left/center/right bowls)
        stand_cols = [glow, (225, 232, 244), (42, 86, 178), (210, 48, 54), (244, 198, 42)]
        for row in range(6):
            yy = 132 + row * 10
            for xx in range(18, SW - 18, 12):
                if (xx // 120) % 2 == 1 and xx % 60 < 10:
                    continue  # Concrete stairs aisles!
                c = stand_cols[(xx + row + rng.randint(0, 3)) % len(stand_cols)]
                dr.rectangle([xx, yy, xx + 7, yy + 6], fill=c)

        # Soft stadium floodlight banks mounted under canopy edge
        for fx in range(48, SW - 48, 72):
            cx_f = fx
            cy_f = int(34 + (1.0 - abs(fx - SW / 2) / (SW / 2)) * 84)
            dr.rectangle([cx_f - 16, cy_f - 6, cx_f + 16, cy_f + 6], fill=(242, 250, 255))

        # Glowing LED adboard ribbon behind grass
        dr.rectangle([0, 194, SW - 1, 206], fill=glow)

        # Perspective striped emerald grass foreground + painted box & corner lines
        n_stripes = 16
        for y in range(206, SH):
            pt = (y - 206) / float(SH - 206)
            for s in range(n_stripes):
                # Fan stripes slightly toward bottom corners for true 3D depth
                u0 = (s / float(n_stripes)) - 0.5
                u1 = ((s + 1) / float(n_stripes)) - 0.5
                spread = 1.0 + pt * 0.45
                x0 = int(SW * 0.5 + u0 * SW * spread)
                x1 = int(SW * 0.5 + u1 * SW * spread)
                col = (48, 122, 36) if (s % 2 == 0) else (64, 144, 46)
                dr.line([(x0, y), (x1, y)], fill=col)

        dr.line([(0, 208), (SW - 1, 208)], fill=(236, 244, 236), width=3)
        dr.polygon([(310, 242), (714, 242), (770, 326), (254, 326)], outline=(236, 244, 236), width=3)
        dr.text((28, SH - 42), label, font=font_sm, fill=(248, 252, 255))
        im.resize((W, H), Image.LANCZOS).save(os.path.join(out_dir, fname), "JPEG", quality=88)

    # Light banner header for Top Türü (Ball Select) modal
    BW, BH = 512, 112
    ban = Image.new("RGB", (BW, BH), (236, 240, 246))
    bdr = ImageDraw.Draw(ban)
    for y in range(BH):
        t = y / float(BH - 1)
        v = int(244 - 38 * t)
        bdr.line([(0, y), (BW - 1, y)], fill=(v, v + 3, min(255, v + 8)))
    cx, cy, rad = BW - 76, BH // 2, 42
    bdr.ellipse([cx - rad - 3, cy + rad - 10, cx + rad + 3, cy + rad + 6], fill=(160, 168, 180))
    bdr.ellipse([cx - rad, cy - rad, cx + rad, cy + rad], fill=(248, 250, 254), outline=(56, 72, 98), width=2)
    pts = []
    for k in range(5):
        ang = -math.pi / 2 + k * 2 * math.pi / 5
        pts.append((cx + math.cos(ang) * 14, cy + math.sin(ang) * 14))
    bdr.polygon(pts, fill=(28, 38, 62))
    for k in range(5):
        ang = -math.pi / 2 + k * 2 * math.pi / 5
        px, py = cx + math.cos(ang) * 32, cy + math.sin(ang) * 32
        bdr.line([pts[k], (px, py)], fill=(80, 96, 126), width=2)
        bdr.polygon(
            [(px + math.cos(ang + i * 1.25) * 9, py + math.sin(ang + i * 1.25) * 9) for i in range(5)],
            fill=(206, 46, 56) if k % 2 == 0 else (28, 108, 206),
        )
    bdr.ellipse([cx - 24, cy - 28, cx - 4, cy - 10], fill=(255, 255, 255))
    ban.save(os.path.join(out_dir, "ball_banner.png"), "PNG", optimize=True)
    print("Upgraded 6 3D-perspective stadium previews & ball_banner.png")


if __name__ == "__main__":
    build_crowd_textures()
    build_adboards()
    build_menu_stadium_and_ball_previews()
