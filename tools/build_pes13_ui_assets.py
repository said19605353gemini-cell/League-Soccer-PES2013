#!/usr/bin/env python3
"""Build PES 2013 UI overlays, icons, vertical tactical pitch, backdrop, and 48-frame menu video."""

import math
import os
import random
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageOps

ROOT = r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer"
BRAIN_DIR = r"C:\Users\SaidNurs\.gemini\antigravity\brain\aadbe33c-9519-4852-9f5a-768875499b10"
SCRATCH = os.path.join(BRAIN_DIR, "scratch")
STADIUM_BG_SRC = os.path.join(BRAIN_DIR, "pes13_stadium_bg_1797201176781.jpg")
STADIUM_BEAMS_SRC = os.path.join(BRAIN_DIR, "pes13_stadium_bg_v2_1797201193814.jpg")
STADIUM_PITCH_SRC = os.path.join(BRAIN_DIR, "pes13_video_3_1797201175945.jpg")
MENU_DIR = os.path.join(ROOT, "data", "media", "menu")
PES13_DIR = os.path.join(MENU_DIR, "pes13")
ICONS_DIR = os.path.join(PES13_DIR, "icons")
DOCK_DIR = os.path.join(PES13_DIR, "dock")
VIDEO_DIR = os.path.join(MENU_DIR, "pes13_video")
BG_DIR = os.path.join(MENU_DIR, "backgrounds")


def load_wide_cover(path: str, size=(1024, 512)) -> Image.Image:
    im = Image.open(path).convert("RGB")
    return ImageOps.fit(im, size, method=Image.Resampling.LANCZOS)


def build_backdrops():
    os.makedirs(BG_DIR, exist_ok=True)
    im = load_wide_cover(STADIUM_BG_SRC, (1024, 512))
    # Subtle bottom atmospheric darkening for crisp white text / dark card integration
    grad = Image.new("RGBA", (1024, 512), (0, 0, 0, 0))
    gd = ImageDraw.Draw(grad)
    for y in range(280, 512):
        alpha = int(170 * ((y - 280) / 232.0) ** 1.3)
        gd.line([(0, y), (1024, y)], fill=(4, 8, 18, alpha))
    combined = Image.alpha_composite(im.convert("RGBA"), grad).convert("RGB")
    combined.save(os.path.join(BG_DIR, "stadium01.png"), "PNG")
    combined.save(os.path.join(BG_DIR, "megabackground01.jpg"), "JPEG", quality=88)
    print("Built stadium01.png & megabackground01.jpg (1024x512).")


def build_video_frames():
    os.makedirs(VIDEO_DIR, exist_ok=True)
    pitch_src = load_wide_cover(STADIUM_PITCH_SRC, (1280, 640))
    beams_src = load_wide_cover(STADIUM_BEAMS_SRC, (1280, 640))
    pitch_mirrored = ImageOps.mirror(pitch_src)
    # Scene 1: packed emerald pitch & crowd; Scene 2: electric-blue truss floodlights;
    # Scene 3: tight mirrored stand & pitch highlight transitioning smoothly back to Scene 1
    scenes = [pitch_src, beams_src, pitch_mirrored]
    total_frames = 48
    n_scenes = len(scenes)
    per_scene = total_frames // n_scenes  # 16 frames per scene
    xfade = 4  # smooth crossfade across final 4 frames of each segment

    rng = random.Random(2013)
    bokeh = [
        (rng.uniform(0.05, 0.95), rng.uniform(0.05, 0.85), rng.uniform(4.0, 14.0), rng.uniform(0.5, 1.4))
        for _ in range(22)
    ]
    flashes = [
        (rng.uniform(0.18, 0.92), rng.uniform(0.28, 0.52), rng.randint(0, total_frames - 1))
        for _ in range(18)
    ]

    for idx in range(total_frames):
        seg = idx // per_scene
        local = idx % per_scene
        im_a = scenes[seg]
        im_b = scenes[(seg + 1) % n_scenes]

        def render_pan(base_im: Image.Image, phase: float, direction: int, seg_idx: int) -> Image.Image:
            # Smooth pan & gentle Ken Burns zoom inside 1280x640 source -> 1024x512 crop
            base_zoom = 1.12 if seg_idx == 2 else 1.05
            zoom = base_zoom + 0.08 * (0.5 - 0.5 * math.cos(math.pi * phase))
            cw = int(1280 / zoom)
            ch = int(640 / zoom)
            shift = phase if direction > 0 else (1.0 - phase)
            x0 = int((1280 - cw) * (0.15 + 0.7 * shift))
            y_bias = 0.22 if seg_idx == 2 else 0.42
            y0 = int((640 - ch) * (y_bias + 0.25 * math.sin(math.pi * phase)))
            cropped = base_im.crop((x0, y0, x0 + cw, y0 + ch))
            return cropped.resize((1024, 512), Image.Resampling.LANCZOS)

        t_a = (seg * per_scene + local) / float(total_frames)
        frame = render_pan(im_a, local / float(per_scene), 1 if seg % 2 == 0 else -1, seg)
        if local >= per_scene - xfade:
            alpha = (local - (per_scene - xfade) + 1) / float(xfade + 1)
            next_seg = (seg + 1) % n_scenes
            next_frame = render_pan(im_b, 0.0, 1 if next_seg % 2 == 0 else -1, next_seg)
            frame = Image.blend(frame, next_frame, alpha)

        # Sweeping stadium light flare, camera flashes in stands, and floating bokeh
        overlay = Image.new("RGBA", (1024, 512), (0, 0, 0, 0))
        od = ImageDraw.Draw(overlay)
        flare_x = int(512 + 340 * math.sin(2.0 * math.pi * (idx / float(total_frames))))
        od.ellipse([flare_x - 140, -60, flare_x + 140, 160], fill=(90, 200, 255, 28))
        od.ellipse([flare_x - 65, -20, flare_x + 65, 85], fill=(210, 245, 255, 42))

        for fx, fy, fframe in flashes:
            dist = min(abs(idx - fframe), total_frames - abs(idx - fframe))
            if dist <= 1:
                cx, cy = int(fx * 1024), int(fy * 512)
                fa = 165 if dist == 0 else 75
                od.ellipse([cx - 8, cy - 8, cx + 8, cy + 8], fill=(235, 250, 255, fa))

        for bx, by, br, spd in bokeh:
            px = int(((bx + spd * (idx / float(total_frames))) % 1.0) * 1024)
            py = int((by - 0.08 * math.sin(2.0 * math.pi * t_a + bx * 6.0)) * 512)
            r = int(br)
            od.ellipse([px - r, py - r, px + r, py + r], fill=(120, 215, 255, 26))

        overlay = overlay.filter(ImageFilter.GaussianBlur(radius=3))
        out = Image.alpha_composite(frame.convert("RGBA"), overlay).convert("RGB")
        out.save(os.path.join(VIDEO_DIR, f"frame_{idx:02d}.jpg"), "JPEG", quality=84)

    print(f"Built {total_frames} animated video frames in pes13_video/.")


def _hex_poly(cx: float, cy: float, r: float, rot_deg: float = 15.0):
    pts = []
    for k in range(6):
        ang = math.radians(rot_deg + k * 60.0)
        pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
    return pts


def build_hex_overlay():
    os.makedirs(PES13_DIR, exist_ok=True)
    W, H = 1024, 512
    # Work at 1x cleanly; draw carbon honeycomb mesh on side wings, transparent center-right viewport
    base = Image.new("RGBA", (W, H), (0, 0, 0, 0))

    # Left and far-right dark navy metallic carbon texture wings (matching Screenshot 1)
    wing_mask = Image.new("L", (W, H), 0)
    wd = ImageDraw.Draw(wing_mask)
    # Left diagonal dark wing
    wd.polygon([(0, 0), (195, 0), (110, 320), (150, 512), (0, 512)], fill=235)
    # Far right diagonal dark wing
    wd.polygon([(945, 0), (1024, 0), (1024, 512), (890, 512), (985, 270)], fill=225)
    # Bottom vignette under ribbon
    for y in range(315, 512):
        a = int(190 * ((y - 315) / 197.0))
        wd.line([(0, y), (W, y)], fill=max(a, 130))

    wing_layer = Image.new("RGBA", (W, H), (6, 16, 36, 255))
    wld = ImageDraw.Draw(wing_layer)
    # Subtle honeycomb dot pattern on wings
    for row in range(0, H, 12):
        off = 7 if (row // 12) % 2 else 0
        for col in range(0, W, 14):
            wld.ellipse([col + off - 3, row - 3, col + off + 3, row + 3], fill=(14, 34, 68, 255))
    wing_layer.putalpha(wing_mask)
    base = Image.alpha_composite(base, wing_layer)

    # Frosted honeycomb semi-transparent left-center hex panel (matches big glass hex in Screenshot 1!)
    glass_poly = _hex_poly(345, 195, 178, rot_deg=14.0)
    glass = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glass)
    gd.polygon(glass_poly, fill=(32, 92, 168, 52))
    # Subtle hex cells inside the glass hexagon
    gmask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(gmask).polygon(glass_poly, fill=255)
    cells = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cd = ImageDraw.Draw(cells)
    for gy in range(20, 380, 14):
        off = 8 if (gy // 14) % 2 else 0
        for gx in range(160, 540, 16):
            cd.ellipse([gx + off - 4, gy - 4, gx + off + 4, gy + 4], fill=(120, 205, 255, 28))
    cells.putalpha(ImageChops.multiply(cells.split()[3], gmask))
    glass = Image.alpha_composite(glass, cells)
    base = Image.alpha_composite(base, glass)

    # Glowing electric-blue PES 2013 hexagon beveled frames (Screenshot 1)
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gld = ImageDraw.Draw(glow)
    hex_frames = [
        _hex_poly(345, 195, 178, rot_deg=14.0),   # Left-center honeycomb hex
        _hex_poly(665, 145, 245, rot_deg=14.0),   # Main hero hex framing the player
        _hex_poly(960, 175, 170, rot_deg=14.0),   # Right edge hex
    ]
    for poly in hex_frames:
        pts = poly + [poly[0]]
        gld.line(pts, fill=(0, 155, 255, 170), width=14, joint="curve")
    glow = glow.filter(ImageFilter.GaussianBlur(radius=4))

    crisp = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cpd = ImageDraw.Draw(crisp)
    for poly in hex_frames:
        pts = poly + [poly[0]]
        cpd.line(pts, fill=(10, 48, 108, 255), width=10, joint="curve")
        cpd.line(pts, fill=(0, 180, 255, 255), width=5, joint="curve")
        cpd.line(pts, fill=(180, 240, 255, 245), width=2, joint="curve")

    base = Image.alpha_composite(base, glow)
    base = Image.alpha_composite(base, crisp)
    out_path = os.path.join(PES13_DIR, "hex_overlay.png")
    base.save(out_path, "PNG")
    print("Built hex_overlay.png (1024x512 RGBA).")


def draw_icon_hd(draw_fn) -> Image.Image:
    # Draw crisp white silhouette at 512x512, add soft cyan/white outer glow, downsample to 128x128
    hd = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    d = ImageDraw.Draw(hd)
    draw_fn(d)
    alpha = hd.split()[3]
    glow_a = alpha.filter(ImageFilter.GaussianBlur(radius=10)).point(lambda p: int(p * 0.55))
    glow = Image.merge("RGBA", (
        Image.new("L", (512, 512), 140),
        Image.new("L", (512, 512), 225),
        Image.new("L", (512, 512), 255),
        glow_a,
    ))
    merged = Image.alpha_composite(glow, hd)
    return merged.resize((128, 128), Image.Resampling.LANCZOS)


def build_icons():
    os.makedirs(ICONS_DIR, exist_ok=True)
    os.makedirs(DOCK_DIR, exist_ok=True)
    W = (246, 251, 255, 255)
    S = (180, 224, 255, 255)

    def ic_match(d: ImageDraw.ImageDraw):
        # Stylized football + motion swooshes
        d.ellipse([110, 110, 402, 402], outline=W, width=22)
        d.polygon([(256, 178), (324, 226), (298, 306), (214, 306), (188, 226)], fill=W)
        for ang in (-90, -18, 54, 126, 198):
            rad = math.radians(ang)
            x1 = 256 + 68 * math.cos(rad)
            y1 = 256 + 68 * math.sin(rad)
            x2 = 256 + 136 * math.cos(rad)
            y2 = 256 + 136 * math.sin(rad)
            d.line([(x1, y1), (x2, y2)], fill=W, width=18)
        d.arc([48, 64, 464, 448], start=195, end=275, fill=S, width=16)

    def ic_league(d: ImageDraw.ImageDraw):
        # Championship trophy silhouette
        d.polygon([(156, 92), (356, 92), (324, 248), (280, 290), (232, 290), (188, 248)], fill=W)
        d.arc([94, 108, 186, 226], start=90, end=270, fill=W, width=20)
        d.arc([326, 108, 418, 226], start=270, end=90, fill=W, width=20)
        d.rectangle([232, 286, 280, 368], fill=W)
        d.rounded_rectangle([168, 366, 344, 424], radius=14, fill=W)

    def ic_career(d: ImageDraw.ImageDraw):
        # Globe + star / Football Life emblem
        d.ellipse([96, 96, 416, 416], outline=W, width=20)
        d.ellipse([168, 96, 344, 416], outline=W, width=16)
        d.line([(96, 256), (416, 256)], fill=W, width=16)
        d.line([(122, 176), (390, 176)], fill=W, width=14)
        d.line([(122, 336), (390, 336)], fill=W, width=14)

    def ic_academy(d: ImageDraw.ImageDraw):
        # 3 training silhouettes standing side-by-side (matches Screenshot 1 Training icon)
        for cx in (148, 256, 364):
            d.ellipse([cx - 28, 100, cx + 28, 156], fill=W)
            d.rounded_rectangle([cx - 34, 168, cx + 34, 304], radius=14, fill=W)
            d.rectangle([cx - 26, 300, cx - 6, 412], fill=W)
            d.rectangle([cx + 6, 300, cx + 26, 412], fill=W)

    def ic_settings(d: ImageDraw.ImageDraw):
        # Dual interlocking gears (matches Screenshot 1 Options)
        for (cx, cy, r_out, r_in, n_t) in [(216, 224, 118, 86, 8), (344, 336, 76, 54, 7)]:
            for k in range(n_t):
                ang = k * (2.0 * math.pi / n_t)
                tx = cx + (r_out + 8) * math.cos(ang)
                ty = cy + (r_out + 8) * math.sin(ang)
                d.ellipse([tx - 20, ty - 20, tx + 20, ty + 20], fill=W)
            d.ellipse([cx - r_out, cy - r_out, cx + r_out, cy + r_out], fill=W)
            d.ellipse([cx - r_in // 2, cy - r_in // 2, cx + r_in // 2, cy + r_in // 2], fill=(0, 0, 0, 0))

    def ic_credits(d: ImageDraw.ImageDraw):
        # Info "i" + magnifier / gallery badge
        d.rounded_rectangle([120, 82, 392, 430], radius=24, outline=W, width=20)
        d.ellipse([232, 134, 280, 182], fill=W)
        d.rounded_rectangle([234, 208, 278, 372], radius=12, fill=W)

    def ic_exit(d: ImageDraw.ImageDraw):
        # Door + exit arrow (matches Screenshot 1 Exit)
        d.polygon([(164, 76), (372, 108), (372, 436), (164, 404)], outline=W, width=18)
        d.polygon([(204, 112), (344, 132), (344, 404), (204, 384)], fill=W)
        d.polygon([(78, 238), (218, 238), (218, 198), (296, 260), (218, 322), (218, 282), (78, 282)], fill=S)

    def dc_kit(d: ImageDraw.ImageDraw):
        # Football jersey icon
        d.polygon([
            (172, 104), (222, 104), (256, 136), (290, 104), (340, 104),
            (436, 176), (394, 246), (346, 214), (346, 418), (166, 418), (166, 214), (118, 246), (76, 176)
        ], fill=W)
        d.line([(208, 104), (256, 152), (304, 104)], fill=(20, 50, 95, 255), width=16)

    def dc_ball(d: ImageDraw.ImageDraw):
        d.ellipse([88, 88, 424, 424], outline=W, width=24)
        d.polygon([(256, 172), (330, 224), (302, 310), (210, 310), (182, 224)], fill=W)
        for ang in (-90, -18, 54, 126, 198):
            rad = math.radians(ang)
            d.line([(256 + 70 * math.cos(rad), 256 + 70 * math.sin(rad)),
                    (256 + 158 * math.cos(rad), 256 + 158 * math.sin(rad))], fill=W, width=18)

    def dc_stadium(d: ImageDraw.ImageDraw):
        # Stadium aerial/oblique bowl
        d.ellipse([64, 148, 448, 364], outline=W, width=22)
        d.ellipse([126, 194, 386, 318], outline=W, width=16)
        d.rectangle([208, 226, 304, 286], outline=S, width=10)
        d.line([(256, 226), (256, 286)], fill=S, width=8)
        d.arc([78, 92, 434, 212], start=195, end=345, fill=W, width=18)

    def dc_gameplan(d: ImageDraw.ImageDraw):
        # Tactics board + nodes
        d.rounded_rectangle([108, 82, 404, 430], radius=18, outline=W, width=20)
        d.line([(108, 256), (404, 256)], fill=W, width=12)
        for nx, ny in [(256, 378), (168, 314), (256, 314), (344, 314), (176, 196), (256, 216), (336, 196), (256, 134)]:
            d.ellipse([nx - 22, ny - 22, nx + 22, ny + 22], fill=W)

    def dc_back(d: ImageDraw.ImageDraw):
        # Left return arrow
        d.polygon([(92, 256), (222, 138), (222, 208), (404, 208), (404, 304), (222, 304), (222, 374)], fill=W)

    def dc_check(d: ImageDraw.ImageDraw):
        d.line([(108, 272), (212, 378), (408, 148)], fill=W, width=42, joint="curve")

    for name, fn in [
        ("match", ic_match), ("league", ic_league), ("career", ic_career),
        ("academy", ic_academy), ("settings", ic_settings), ("credits", ic_credits), ("exit", ic_exit)
    ]:
        draw_icon_hd(fn).save(os.path.join(ICONS_DIR, f"{name}.png"), "PNG")

    for name, fn in [
        ("kit", dc_kit), ("ball", dc_ball), ("stadium", dc_stadium),
        ("gameplan", dc_gameplan), ("settings", ic_settings), ("back", dc_back), ("check", dc_check)
    ]:
        draw_icon_hd(fn).save(os.path.join(DOCK_DIR, f"{name}.png"), "PNG")

    print("Built PES 2013 main icons (7) and dock icons (7).")


def build_vertical_pitch():
    os.makedirs(PES13_DIR, exist_ok=True)
    S = 512
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # Rounded pitch background with subtle border
    d.rounded_rectangle([4, 4, S - 5, S - 5], radius=16, fill=(76, 128, 38, 255))

    # Mowed alternating horizontal grass bands (10 bands) matching Screenshot 3
    pitch_layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    pd = ImageDraw.Draw(pitch_layer)
    bands = 10
    band_h = (S - 28) / bands
    for b in range(bands):
        y0 = int(14 + b * band_h)
        y1 = int(14 + (b + 1) * band_h) + 1
        col = (94, 144, 46, 255) if b % 2 == 0 else (112, 162, 58, 255)
        pd.rectangle([14, y0, S - 14, y1], fill=col)

    # Crisp white pitch markings
    line_col = (242, 248, 240, 235)
    lw = 3
    m = 26
    # Touchline rectangle
    pd.rectangle([m, m, S - m, S - m], outline=line_col, width=lw)
    # Halfway line & center circle
    pd.line([(m, S // 2), (S - m, S // 2)], fill=line_col, width=lw)
    pd.ellipse([S // 2 - 58, S // 2 - 58, S // 2 + 58, S // 2 + 58], outline=line_col, width=lw)
    pd.ellipse([S // 2 - 5, S // 2 - 5, S // 2 + 5, S // 2 + 5], fill=line_col)

    # Top penalty box (goal & 6-yard & 18-yard + arc)
    pd.rectangle([S // 2 - 118, m, S // 2 + 118, m + 82], outline=line_col, width=lw)
    pd.rectangle([S // 2 - 52, m, S // 2 + 52, m + 30], outline=line_col, width=lw)
    pd.arc([S // 2 - 42, m + 54, S // 2 + 42, m + 112], start=18, end=162, fill=line_col, width=lw)

    # Bottom penalty box
    pd.rectangle([S // 2 - 118, S - m - 82, S // 2 + 118, S - m], outline=line_col, width=lw)
    pd.rectangle([S // 2 - 52, S - m - 30, S // 2 + 52, S - m], outline=line_col, width=lw)
    pd.arc([S // 2 - 42, S - m - 112, S // 2 + 42, S - m - 54], start=198, end=342, fill=line_col, width=lw)

    # Rounded mask + crisp outer silver-white frame
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([6, 6, S - 7, S - 7], radius=14, fill=255)
    pitch_layer.putalpha(ImageChops.multiply(pitch_layer.split()[3], mask))
    img = Image.alpha_composite(img, pitch_layer)
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([4, 4, S - 5, S - 5], radius=16, outline=(228, 236, 245, 245), width=3)

    img.save(os.path.join(PES13_DIR, "pitch_vertical.png"), "PNG")
    print("Built pitch_vertical.png (512x512 RGBA).")


def build_contact_sheet():
    sheet = Image.new("RGB", (896, 384), (10, 26, 52))
    sd = ImageDraw.Draw(sheet)
    icons = [
        ("match", os.path.join(ICONS_DIR, "match.png")),
        ("league", os.path.join(ICONS_DIR, "league.png")),
        ("career", os.path.join(ICONS_DIR, "career.png")),
        ("academy", os.path.join(ICONS_DIR, "academy.png")),
        ("settings", os.path.join(ICONS_DIR, "settings.png")),
        ("credits", os.path.join(ICONS_DIR, "credits.png")),
        ("exit", os.path.join(ICONS_DIR, "exit.png")),
        ("kit", os.path.join(DOCK_DIR, "kit.png")),
        ("ball", os.path.join(DOCK_DIR, "ball.png")),
        ("stadium", os.path.join(DOCK_DIR, "stadium.png")),
        ("gameplan", os.path.join(DOCK_DIR, "gameplan.png")),
        ("dock_set", os.path.join(DOCK_DIR, "settings.png")),
        ("back", os.path.join(DOCK_DIR, "back.png")),
        ("check", os.path.join(DOCK_DIR, "check.png")),
    ]
    for i, (label, path) in enumerate(icons):
        r, c = divmod(i, 7)
        x0, y0 = c * 128, r * 192
        im = Image.open(path).convert("RGBA")
        sheet.paste(im, (x0, y0 + 8), im)
        sd.text((x0 + 18, y0 + 148), label, fill=(220, 240, 255))
    out = os.path.join(SCRATCH, "pes13_icons_preview.png")
    sheet.save(out, "PNG")
    print("Saved icon contact sheet:", out)


def main():
    build_backdrops()
    build_video_frames()
    build_hex_overlay()
    build_icons()
    build_vertical_pitch()
    build_contact_sheet()


if __name__ == "__main__":
    main()
