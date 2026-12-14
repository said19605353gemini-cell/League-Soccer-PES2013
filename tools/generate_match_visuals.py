#!/usr/bin/env python3
"""
Generate pre-match customizable visual assets:
1. 4 new stylized match ball textures + .ase/.object files in data/media/objects/balls/
2. 4 new stadium themes (custom stands, apron, wall & LED adboards) in data/media/objects/stadiums/
3. Alternate 3rd kits (_kit_03.png) for teams without a 3rd kit
4. 4 new expressive goal celebration .anim files in data/media/animations/celebration/
"""

import math
import os
import random
from PIL import Image, ImageDraw, ImageFont

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
DATA_DIR = os.path.join(REPO_ROOT, "data")
MEDIA_DIR = os.path.join(DATA_DIR, "media")


# ---------------------------------------------------------------------------
# 1. Match Balls (1024x1024 Power-Of-Two)
# ---------------------------------------------------------------------------
def build_balls() -> None:
    balls_dir = os.path.join(MEDIA_DIR, "objects", "balls")
    with open(os.path.join(balls_dir, "generic.ase"), "r", encoding="utf-8") as f:
        base_ase = f.read()

    specs = [
        ("classic", "Classic Panel Pro", (245, 245, 245), (26, 26, 30), (190, 195, 200)),
        ("champions", "Starball Europe", (242, 246, 255), (16, 48, 128), (185, 208, 245)),
        ("winter", "Hi-Vis Winter Pro", (255, 138, 18), (22, 34, 64), (255, 224, 48)),
        ("superlig", "Super Lig Official", (246, 246, 248), (204, 24, 34), (218, 178, 52)),
    ]

    for key, _title, base_col, p_col, accent_col in specs:
        tex_name = f"ball_{key}.png"
        tex_path = os.path.join(balls_dir, tex_name)
        w, h = 1024, 1024
        img = Image.new("RGB", (w, h), base_col)
        draw = ImageDraw.Draw(img)

        # Subtle hexagonal seam lines
        seam_col = (
            max(0, base_col[0] - 42),
            max(0, base_col[1] - 42),
            max(0, base_col[2] - 42),
        )
        rows = 8
        cols = 12
        for r in range(rows + 1):
            y = int(r * h / rows)
            for c in range(cols + 1):
                x = int((c + (0.5 if r % 2 else 0.0)) * w / cols) % w
                rad = 54
                if (r + c) % 3 == 0:
                    if key == "champions":
                        # 5-point star panel
                        pts = []
                        for k in range(10):
                            ang = k * math.pi / 5.0 - math.pi / 2.0
                            rr = rad * (1.05 if k % 2 == 0 else 0.45)
                            pts.append((x + rr * math.cos(ang), y + rr * math.sin(ang)))
                        draw.polygon(pts, fill=p_col, outline=accent_col)
                    elif key == "superlig":
                        pts = []
                        for k in range(6):
                            ang = k * math.pi / 3.0
                            pts.append((x + rad * math.cos(ang), y + rad * math.sin(ang)))
                        draw.polygon(pts, fill=p_col, outline=accent_col)
                        draw.ellipse((x - 16, y - 16, x + 16, y + 16), fill=accent_col)
                    else:
                        pts = []
                        for k in range(5):
                            ang = k * 2.0 * math.pi / 5.0 - math.pi / 2.0
                            pts.append((x + rad * math.cos(ang), y + rad * math.sin(ang)))
                        draw.polygon(pts, fill=p_col, outline=seam_col)
                else:
                    pts = []
                    for k in range(6):
                        ang = k * math.pi / 3.0
                        pts.append((x + (rad - 6) * math.cos(ang), y + (rad - 6) * math.sin(ang)))
                    draw.polygon(pts, outline=seam_col)
        # Dynamic speed stripes
        for sy in (240, 512, 780):
            draw.rectangle((0, sy - 10, w, sy + 10), fill=accent_col)

        img.save(tex_path, "PNG")

        ase_content = base_ase.replace(
            '*BITMAP "media/objects/balls/ball.jpg"',
            f'*BITMAP "media/objects/balls/{tex_name}"',
        )
        with open(os.path.join(balls_dir, f"{key}.ase"), "w", encoding="utf-8") as f:
            f.write(ase_content)

        obj_content = (
            "<object>\n\n"
            "\t<geometry>\n"
            f"\t\t<filename>{key}.ase</filename>\n"
            f"\t\t<name>{key} ball</name>\n"
            "\t\t<position>0, 0, 0</position>\n"
            "\t\t<localmode>absolute</localmode>\n"
            "\t</geometry>\n\n"
            "</object>\n"
        )
        with open(os.path.join(balls_dir, f"{key}.object"), "w", encoding="utf-8") as f:
            f.write(obj_content)
    print(f"Generated {len(specs)} ball variants in {balls_dir}")


# ---------------------------------------------------------------------------
# 2. Stadium Themes (All textures preserve original Power-of-Two sizes!)
# ---------------------------------------------------------------------------
def tint_banner(w: int, h: int, bg: tuple[int, int, int], accent: tuple[int, int, int], text: str, text_col: tuple[int, int, int]) -> Image.Image:
    img = Image.new("RGB", (w, h), bg)
    draw = ImageDraw.Draw(img)
    # Border & geometric stripes
    stripe_w = max(8, w // 16)
    for x in range(0, w, stripe_w * 2):
        draw.rectangle((x, 0, x + stripe_w // 2, h), fill=accent)
    draw.rectangle((0, 0, w - 1, max(3, h // 12)), fill=accent)
    draw.rectangle((0, h - max(3, h // 12), w - 1, h - 1), fill=accent)
    if text:
        try:
            font = ImageFont.truetype("arialbd.ttf", max(10, min(h - 4, 28)))
        except Exception:
            font = ImageFont.load_default()
        draw.text((24, max(0, (h - 24) // 2)), text, fill=text_col, font=font)
        draw.text((w // 2 + 24, max(0, (h - 24) // 2)), text, fill=text_col, font=font)
    return img


def build_stadiums() -> None:
    stadiums_root = os.path.join(MEDIA_DIR, "objects", "stadiums")
    test_ase_path = os.path.join(stadiums_root, "test", "test.ase")
    pitch_ase_path = os.path.join(stadiums_root, "test", "pitch.ase")
    with open(test_ase_path, "r", encoding="utf-8") as f:
        base_test_ase = f.read()
    with open(pitch_ase_path, "r", encoding="utf-8") as f:
        base_pitch_ase = f.read()

    base_floor01 = Image.open(os.path.join(stadiums_root, "test", "floor01wall.png")).convert("RGB")
    base_floor02 = Image.open(os.path.join(stadiums_root, "test", "floor02wall.png")).convert("RGB")

    # (id, apron_rgb, ad_bg, ad_accent, ad_text, wall_tint)
    themes = [
        ("ataturk", (120, 28, 34), (170, 18, 28), (245, 245, 245), "SUPER LIG  |  TURKIYE ARENA", (175, 45, 52)),
        ("kadikoy", (24, 48, 96), (16, 36, 88), (242, 204, 24), "KADIKOY  |  SARI LACIVERT", (35, 68, 128)),
        ("aslantepe", (112, 22, 28), (156, 18, 24), (240, 178, 18), "ASLANTEPE  |  SARI KIRMIZI", (162, 36, 36)),
        ("champions", (22, 34, 72), (14, 28, 68), (195, 215, 255), "EUROPEAN CHAMPIONS ARENA", (32, 54, 112)),
    ]

    for key, apron, ad_bg, ad_acc, ad_txt, wall_tint in themes:
        sdir = os.path.join(stadiums_root, key)
        os.makedirs(sdir, exist_ok=True)

        # 1. Pitch apron floor (256x256 RGB)
        apron_img = Image.new("RGB", (256, 256), apron)
        adraw = ImageDraw.Draw(apron_img)
        for y in range(0, 256, 16):
            adraw.line((0, y, 255, y), fill=(max(0, apron[0] - 10), max(0, apron[1] - 10), max(0, apron[2] - 10)))
        apron_img.save(os.path.join(sdir, "apron.png"), "PNG")

        # 2. Crowd / seat banner wall tint (512x128 & 512x256)
        w1 = Image.blend(base_floor01, Image.new("RGB", base_floor01.size, wall_tint), 0.42)
        w1.save(os.path.join(sdir, "floor01wall.png"), "PNG")
        w2 = Image.blend(base_floor02, Image.new("RGB", base_floor02.size, wall_tint), 0.42)
        w2.save(os.path.join(sdir, "floor02wall.png"), "PNG")

        # 3. LED perimeter adboards (1024x16 abstractads + 512x128 main boards)
        abs_img = tint_banner(1024, 16, ad_bg, ad_acc, "", (255, 255, 255))
        abs_img.save(os.path.join(sdir, "abstractads.png"), "PNG")
        main_ad = tint_banner(512, 64, ad_bg, ad_acc, ad_txt, (255, 255, 255))
        main_ad.save(os.path.join(sdir, "adboard.png"), "PNG")

        # 4. Copy & patch .ase/.object cleanly
        ase_text = base_test_ase
        ase_text = ase_text.replace(
            '"media/textures/stadium/greenish_floor.png"',
            f'"media/objects/stadiums/{key}/apron.png"',
        )
        ase_text = ase_text.replace(
            '"media/objects/stadiums/test/floor01wall.png"',
            f'"media/objects/stadiums/{key}/floor01wall.png"',
        )
        ase_text = ase_text.replace(
            '"media/objects/stadiums/test/floor02wall.png"',
            f'"media/objects/stadiums/{key}/floor02wall.png"',
        )
        ase_text = ase_text.replace(
            '"media/objects/stadiums/test/abstractads.png"',
            f'"media/objects/stadiums/{key}/abstractads.png"',
        )
        ase_text = ase_text.replace(
            '"media/textures/stadium/ad_placeholder.jpg"',
            f'"media/objects/stadiums/{key}/adboard.png"',
        )
        with open(os.path.join(sdir, f"{key}.ase"), "w", encoding="utf-8") as f:
            f.write(ase_text)

        pitch_text = base_pitch_ase.replace(
            '"media/textures/stadium/greenish_floor.png"',
            f'"media/objects/stadiums/{key}/apron.png"',
        )
        with open(os.path.join(sdir, "pitch.ase"), "w", encoding="utf-8") as f:
            f.write(pitch_text)

        obj_text = (
            "<object>\n\n"
            "\t<geometry>\n"
            "\t\t<filename>pitch.ase</filename>\n"
            "\t\t<name>pitch</name>\n"
            "\t\t<position>0, 0, 0</position>\n"
            "\t\t<rotation>0, 0, 0, 0</rotation>\n"
            "\t\t<properties>\n"
            "\t\t\t<physicable>false</physicable>\n"
            "\t\t\t<movable>false</movable>\n"
            "\t\t</properties>\n"
            "\t</geometry>\n\n"
            "\t<geometry>\n"
            f"\t\t<filename>{key}.ase</filename>\n"
            f"\t\t<name>{key} stadium</name>\n"
            "\t\t<position>0, 0, 0</position>\n"
            "\t\t<rotation>0, 0, 0, 0</rotation>\n"
            "\t\t<properties>\n"
            "\t\t\t<physicable>true</physicable>\n"
            "\t\t\t<physics_collision_type>box</physics_collision_type>\n"
            "\t\t\t<physics_collision_box_x>200</physics_collision_box_x>\n"
            "\t\t\t<physics_collision_box_y>100</physics_collision_box_y>\n"
            "\t\t\t<physics_collision_box_z>0.01</physics_collision_box_z>\n"
            "\t\t\t<movable>false</movable>\n"
            "\t\t</properties>\n"
            "\t</geometry>\n\n"
            "</object>\n"
        )
        with open(os.path.join(sdir, f"{key}.object"), "w", encoding="utf-8") as f:
            f.write(obj_text)
    print(f"Generated {len(themes)} stadium themes in {stadiums_root}")


# ---------------------------------------------------------------------------
# 3. Alternate 3rd Kits (*_kit_03.png, 1024x1024 Power-of-Two)
# ---------------------------------------------------------------------------
def build_third_kits() -> None:
    teams_root = os.path.join(DATA_DIR, "databases", "default", "images_teams")
    tpl_path = os.path.join(MEDIA_DIR, "objects", "players", "textures", "kit_template.png")
    if not os.path.exists(tpl_path):
        return
    tpl = Image.open(tpl_path).convert("RGBA")
    r_tpl, g_tpl, b_tpl, a_tpl = tpl.split()
    created = 0

    # Derive crisp high-contrast 3rd kit for every team that lacks *_kit_03.png
    palette = [
        ((24, 28, 36), (225, 185, 62)),   # Obsidian & Gold
        ((18, 52, 92), (96, 205, 255)),   # Midnight Navy & Cyan
        ((32, 82, 54), (240, 240, 232)),  # Emerald & Cream
        ((96, 22, 48), (242, 198, 210)),  # Burgundy & Rose
    ]
    idx = 0
    for dirpath, _dirnames, filenames in os.walk(teams_root):
        for fn in sorted(filenames):
            if not fn.endswith("_kit_01.png"):
                continue
            prefix = fn[: -len("_kit_01.png")]
            out_path = os.path.join(dirpath, f"{prefix}_kit_03.png")
            if os.path.exists(out_path):
                idx += 1
                continue
            p_col, s_col = palette[idx % len(palette)]
            idx += 1
            base = Image.new("RGBA", tpl.size, p_col + (255,))
            # Dynamic diagonal/chest sash on the kit UV area (top-left/upper jersey body)
            od = ImageDraw.Draw(base)
            od.rectangle((0, 0, tpl.width, 80), fill=s_col + (255,))
            od.polygon([(0, 280), (tpl.width, 140), (tpl.width, 230), (0, 370)], fill=s_col + (255,))
            od.rectangle((0, 520, tpl.width, 560), fill=s_col + (255,))
            # Composite template shading on top
            comp = Image.alpha_composite(base, tpl).convert("RGB")
            comp.save(out_path, "PNG")
            created += 1
    print(f"Generated {created} 3rd kit textures across {teams_root}")


# ---------------------------------------------------------------------------
# 4. Expressive Goal Celebration Animations
# ---------------------------------------------------------------------------
def norm_q(x: float, y: float, z: float, w: float) -> tuple[float, float, float, float]:
    m = math.sqrt(x * x + y * y + z * z + w * w)
    if m < 1e-6:
        return (0.0, 0.0, 0.0, 1.0)
    return (x / m, y / m, z / m, w / m)


def axis_q(ax: float, ay: float, az: float, deg: float) -> tuple[float, float, float, float]:
    rad = math.radians(deg) * 0.5
    s = math.sin(rad)
    c = math.cos(rad)
    return norm_q(ax * s, ay * s, az * s, c)


def fmt_frames(frames: list[tuple[int, tuple[float, ...]]]) -> str:
    parts = []
    for fr, vals in frames:
        parts.append(str(fr))
        for v in vals:
            parts.append(f"{v:.6f}")
    return ",".join(parts)


def write_celebration_anim(rel_path: str, tracks: dict[str, list[tuple[int, tuple[float, ...]]]], sv1: int, sv2: int) -> None:
    out_path = os.path.join(MEDIA_DIR, "animations", "celebration", rel_path)
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    order = [
        "player", "body", "middle", "neck",
        "left_shoulder", "left_elbow", "right_shoulder", "right_elbow",
        "left_thigh", "left_knee", "left_ankle",
        "right_thigh", "right_knee", "right_ankle",
    ]
    lines = []
    for joint in order:
        lines.append(f"{joint},{fmt_frames(tracks[joint])}")
    lines.append(f"<specialvar1>\n\t{sv1}\n</specialvar1>")
    lines.append(f"<specialvar2>\n\t{sv2}\n</specialvar2>")
    lines.append("<type>\n\tspecial\n</type>")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


def build_celebrations() -> None:
    id_q = (0.0, 0.0, 0.0, 1.0)
    rest_l_sh = (-0.06, -0.18, 0.04, 0.98)
    rest_r_sh = (0.06, 0.18, -0.04, 0.98)
    rest_el = (-0.30, 0.0, 0.0, 0.95)
    l_up = (-0.68, -0.62, 0.04, 0.39)
    r_up = (-0.58, 0.72, -0.06, 0.37)
    l_wing = (-0.12, -0.70, 0.10, 0.69)
    r_wing = (-0.12, 0.70, -0.10, 0.69)

    # 1. Knee Slide (specialvar1=1, specialvar2=3)
    knee_slide = {
        "player": [(0, (0.0, 0.0, -0.10)), (20, (0.0, -0.75, -0.22)), (65, (0.0, -2.15, -0.34)), (135, (0.0, -2.55, -0.34)), (195, (0.0, -2.65, -0.05))],
        "body": [(0, axis_q(1, 0, 0, -10)), (25, axis_q(1, 0, 0, 22)), (130, axis_q(1, 0, 0, 25)), (195, id_q)],
        "middle": [(0, id_q), (45, axis_q(1, 0, 0, -14)), (135, axis_q(1, 0, 0, -16)), (195, id_q)],
        "neck": [(0, id_q), (35, axis_q(1, 0, 0, -18)), (135, axis_q(1, 0, 0, -15)), (195, id_q)],
        "left_shoulder": [(0, rest_l_sh), (25, l_up), (135, l_wing), (195, rest_l_sh)],
        "left_elbow": [(0, rest_el), (45, (-0.12, 0.0, 0.0, 0.99)), (135, (-0.15, 0.0, 0.0, 0.99)), (195, rest_el)],
        "right_shoulder": [(0, rest_r_sh), (25, r_up), (135, r_wing), (195, rest_r_sh)],
        "right_elbow": [(0, rest_el), (45, (-0.12, 0.0, 0.0, 0.99)), (135, (-0.15, 0.0, 0.0, 0.99)), (195, rest_el)],
        "left_thigh": [(0, axis_q(1, 0, 0, -15)), (25, axis_q(1, 0, 0, 38)), (135, axis_q(1, 0, 0, 38)), (195, axis_q(1, 0, 0, -10))],
        "left_knee": [(0, axis_q(1, 0, 0, 22)), (25, axis_q(1, 0, 0, 108)), (135, axis_q(1, 0, 0, 108)), (195, axis_q(1, 0, 0, 16))],
        "left_ankle": [(0, id_q), (35, axis_q(1, 0, 0, -35)), (135, axis_q(1, 0, 0, -35)), (195, id_q)],
        "right_thigh": [(0, axis_q(1, 0, 0, -15)), (25, axis_q(1, 0, 0, 38)), (135, axis_q(1, 0, 0, 38)), (195, axis_q(1, 0, 0, -10))],
        "right_knee": [(0, axis_q(1, 0, 0, 22)), (25, axis_q(1, 0, 0, 108)), (135, axis_q(1, 0, 0, 108)), (195, axis_q(1, 0, 0, 16))],
        "right_ankle": [(0, id_q), (35, axis_q(1, 0, 0, -35)), (135, axis_q(1, 0, 0, -35)), (195, id_q)],
    }
    write_celebration_anim("happy_kneeslide/000_decel_decel.anim", knee_slide, 1, 3)

    # 2. SIUUU Jump & Spread Arms (specialvar1=1, specialvar2=4)
    jump_siu = {
        "player": [(0, (0.0, 0.0, -0.08)), (22, (0.0, -0.60, 0.42)), (46, (0.0, -1.05, 0.02)), (140, (0.0, -1.10, -0.02)), (185, (0.0, -1.12, -0.02))],
        "body": [(0, axis_q(1, 0, 0, -8)), (22, axis_q(0, 0, 1, 90)), (46, axis_q(0, 0, 1, 180)), (140, axis_q(0, 0, 1, 180)), (185, id_q)],
        "middle": [(0, id_q), (24, axis_q(1, 0, 0, -12)), (52, axis_q(1, 0, 0, 14)), (140, axis_q(1, 0, 0, 10)), (185, id_q)],
        "neck": [(0, id_q), (46, axis_q(1, 0, 0, -15)), (140, axis_q(1, 0, 0, -12)), (185, id_q)],
        "left_shoulder": [(0, rest_l_sh), (20, l_up), (48, l_wing), (140, (-0.10, -0.58, 0.25, 0.76)), (185, rest_l_sh)],
        "left_elbow": [(0, rest_el), (48, (-0.08, 0.0, 0.0, 0.996)), (185, rest_el)],
        "right_shoulder": [(0, rest_r_sh), (20, r_up), (48, r_wing), (140, (-0.10, 0.58, -0.25, 0.76)), (185, rest_r_sh)],
        "right_elbow": [(0, rest_el), (48, (-0.08, 0.0, 0.0, 0.996)), (185, rest_el)],
        "left_thigh": [(0, axis_q(1, 0, 0, -18)), (22, axis_q(1, 0, 0, -35)), (48, axis_q(0, 1, 0, -18)), (140, axis_q(0, 1, 0, -16)), (185, axis_q(1, 0, 0, -10))],
        "left_knee": [(0, axis_q(1, 0, 0, 35)), (22, axis_q(1, 0, 0, 58)), (48, axis_q(1, 0, 0, 16)), (185, axis_q(1, 0, 0, 18))],
        "left_ankle": [(0, id_q), (48, id_q), (185, id_q)],
        "right_thigh": [(0, axis_q(1, 0, 0, -18)), (22, axis_q(1, 0, 0, -35)), (48, axis_q(0, 1, 0, 18)), (140, axis_q(0, 1, 0, 16)), (185, axis_q(1, 0, 0, -10))],
        "right_knee": [(0, axis_q(1, 0, 0, 35)), (22, axis_q(1, 0, 0, 58)), (48, axis_q(1, 0, 0, 16)), (185, axis_q(1, 0, 0, 18))],
        "right_ankle": [(0, id_q), (48, id_q), (185, id_q)],
    }
    write_celebration_anim("happy_jump_siu/000_decel_decel.anim", jump_siu, 1, 4)

    # 3. Airplane Arms Spread (specialvar1=1, specialvar2=5)
    airplane = {
        "player": [(0, (0.0, 0.0, -0.05)), (60, (0.0, -1.2, -0.05)), (130, (0.0, -2.4, -0.05)), (170, (0.0, -2.8, -0.05))],
        "body": [(0, axis_q(1, 0, 0, -14)), (50, norm_q(-0.10, 0.14, 0.05, 0.98)), (110, norm_q(-0.10, -0.14, -0.05, 0.98)), (170, id_q)],
        "middle": [(0, id_q), (50, axis_q(0, 1, 0, 14)), (110, axis_q(0, 1, 0, -14)), (170, id_q)],
        "neck": [(0, id_q), (80, axis_q(1, 0, 0, -10)), (170, id_q)],
        "left_shoulder": [(0, rest_l_sh), (20, l_wing), (140, l_wing), (170, rest_l_sh)],
        "left_elbow": [(0, rest_el), (25, (-0.06, 0.0, 0.0, 0.998)), (140, (-0.06, 0.0, 0.0, 0.998)), (170, rest_el)],
        "right_shoulder": [(0, rest_r_sh), (20, r_wing), (140, r_wing), (170, rest_r_sh)],
        "right_elbow": [(0, rest_el), (25, (-0.06, 0.0, 0.0, 0.998)), (140, (-0.06, 0.0, 0.0, 0.998)), (170, rest_el)],
        "left_thigh": [(0, axis_q(1, 0, 0, -28)), (40, axis_q(1, 0, 0, 22)), (80, axis_q(1, 0, 0, -28)), (120, axis_q(1, 0, 0, 22)), (170, axis_q(1, 0, 0, -10))],
        "left_knee": [(0, axis_q(1, 0, 0, 48)), (40, axis_q(1, 0, 0, 18)), (80, axis_q(1, 0, 0, 48)), (120, axis_q(1, 0, 0, 18)), (170, axis_q(1, 0, 0, 18))],
        "left_ankle": [(0, id_q), (170, id_q)],
        "right_thigh": [(0, axis_q(1, 0, 0, 22)), (40, axis_q(1, 0, 0, -28)), (80, axis_q(1, 0, 0, 22)), (120, axis_q(1, 0, 0, -28)), (170, axis_q(1, 0, 0, -10))],
        "right_knee": [(0, axis_q(1, 0, 0, 18)), (40, axis_q(1, 0, 0, 48)), (80, axis_q(1, 0, 0, 18)), (120, axis_q(1, 0, 0, 48)), (170, axis_q(1, 0, 0, 18))],
        "right_ankle": [(0, id_q), (170, id_q)],
    }
    write_celebration_anim("happy_airplane/000.anim", airplane, 1, 5)

    # 4. Double Fist Pump Cheer (specialvar1=1, specialvar2=6)
    fist_pump = {
        "player": [(0, (0.0, 0.0, -0.06)), (50, (0.0, 0.0, -0.08)), (110, (0.0, 0.0, -0.06))],
        "body": [(0, id_q), (25, axis_q(1, 0, 0, -6)), (60, axis_q(1, 0, 0, 10)), (110, id_q)],
        "middle": [(0, id_q), (25, axis_q(1, 0, 0, -8)), (60, axis_q(1, 0, 0, 12)), (110, id_q)],
        "neck": [(0, id_q), (40, axis_q(1, 0, 0, -14)), (110, id_q)],
        "left_shoulder": [(0, rest_l_sh), (22, l_up), (50, rest_l_sh), (78, l_up), (110, rest_l_sh)],
        "left_elbow": [(0, rest_el), (22, (-0.75, 0.0, 0.0, 0.66)), (50, rest_el), (78, (-0.75, 0.0, 0.0, 0.66)), (110, rest_el)],
        "right_shoulder": [(0, rest_r_sh), (22, r_up), (50, rest_r_sh), (78, r_up), (110, rest_r_sh)],
        "right_elbow": [(0, rest_el), (22, (-0.75, 0.0, 0.0, 0.66)), (50, rest_el), (78, (-0.75, 0.0, 0.0, 0.66)), (110, rest_el)],
        "left_thigh": [(0, axis_q(1, 0, 0, -12)), (50, axis_q(1, 0, 0, -16)), (110, axis_q(1, 0, 0, -12))],
        "left_knee": [(0, axis_q(1, 0, 0, 22)), (50, axis_q(1, 0, 0, 30)), (110, axis_q(1, 0, 0, 22))],
        "left_ankle": [(0, axis_q(1, 0, 0, -10)), (110, axis_q(1, 0, 0, -10))],
        "right_thigh": [(0, axis_q(1, 0, 0, -12)), (50, axis_q(1, 0, 0, -16)), (110, axis_q(1, 0, 0, -12))],
        "right_knee": [(0, axis_q(1, 0, 0, 22)), (50, axis_q(1, 0, 0, 30)), (110, axis_q(1, 0, 0, 22))],
        "right_ankle": [(0, axis_q(1, 0, 0, -10)), (110, axis_q(1, 0, 0, -10))],
    }
    write_celebration_anim("happy_fistpump/000.anim", fist_pump, 1, 6)
    print("Generated 4 celebration animations in data/media/animations/celebration/")


def main() -> None:
    build_balls()
    build_stadiums()
    build_third_kits()
    build_celebrations()


if __name__ == "__main__":
    main()
