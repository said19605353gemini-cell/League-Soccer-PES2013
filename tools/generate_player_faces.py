#!/usr/bin/env python3
"""Remap head UVs in fullbody.ase and generate 16 photorealistic 1024x1024 player face textures."""

from __future__ import annotations

import math
import random
import re
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageStat

# Target skin tones sampled directly from data/media/objects/players/textures/skin01..04.png
TARGET_SKIN_RGB = {
    1: (228.0, 185.0, 163.0),
    2: (183.0, 151.0, 132.0),
    3: (144.0, 115.0, 96.0),
    4: (102.0, 74.0, 55.0),
}

FACIAL_STYLES = ("clean", "stubble", "beard", "goatee")

# Source studio portraits generated in brain/scratch or passed in
DEFAULT_BRAIN_DIR = Path(
    r"C:\Users\SaidNurs\.gemini\antigravity\brain\aadbe33c-9519-4852-9f5a-768875499b10"
)

# Measured landmarks (normalized [0..1]) on each 1024x1024 portrait:
# (left_eye_x, left_eye_y, right_eye_x, right_eye_y, mouth_y, cheek_box)
PORTRAIT_SPECS = {
    1: {
        "file": "portrait_skin1_1797191567918.jpg",
        "le": (0.394, 0.441),
        "re": (0.599, 0.442),
        "mouth_y": 0.662,
        "cheek": (0.33, 0.52, 0.39, 0.58),
    },
    3: {
        "file": "portrait_skin3_1797191568578.jpg",
        "le": (0.402, 0.394),
        "re": (0.590, 0.394),
        "mouth_y": 0.600,
        "cheek": (0.33, 0.48, 0.39, 0.54),
    },
    4: {
        "file": "portrait_skin4_1797191564769.jpg",
        "le": (0.388, 0.412),
        "re": (0.604, 0.413),
        "mouth_y": 0.658,
        "cheek": (0.33, 0.51, 0.39, 0.57),
    },
}

# Exact UV targets derived from fullbody.ase Obj "head" vertices (1024x1024):
# Eye sockets (v17..20 / v18..19) sit around y=468, mouth above chin (v57..58) around y=635
TARGET_SIZE = 1024
TARGET_LE = (444.0, 468.0)
TARGET_RE = (580.0, 468.0)
TARGET_MOUTH_Y = 635.0


def clamp_u8(v: float) -> int:
    return max(0, min(255, int(round(v))))


def remap_head_uvs(ase_path: Path) -> None:
    text = ase_path.read_text(encoding="utf-8", errors="ignore")
    marker_alt = re.search(r'\*GEOMOBJECT\s*\{\s*\*NODE_NAME\s+"head"', text)
    if not marker_alt:
        raise RuntimeError('Could not find *GEOMOBJECT "head" in fullbody.ase')
    start = marker_alt.start()

    next_geom = text.find("*GEOMOBJECT", start + 12)
    end = next_geom if next_geom != -1 else len(text)
    head_blk = text[start:end]

    verts: dict[int, tuple[float, float, float]] = {}
    for m in re.finditer(r'\*MESH_VERTEX\s+(\d+)\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)', head_blk):
        verts[int(m.group(1))] = (float(m.group(2)), float(m.group(3)), float(m.group(4)))

    faces: list[tuple[int, int, int, int]] = []
    for m in re.finditer(r'\*MESH_FACE\s+(\d+):\s+A:\s*(\d+)\s+B:\s*(\d+)\s+C:\s*(\d+)', head_blk):
        faces.append((int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))))

    if not verts or not faces:
        raise RuntimeError("Parsed empty vertices or faces in head block")

    ys = [v[1] for v in verts.values()]
    zs = [v[2] for v in verts.values()]
    cy = 0.5 * (min(ys) + max(ys))
    z_min, z_max = min(zs), max(zs)
    z_span = max(1e-5, z_max - z_min)

    base_uv: dict[int, tuple[float, float]] = {}
    for vid in range(len(verts)):
        x, y, z = verts[vid]
        dy = y - cy
        angle = math.atan2(x, -dy)  # [-pi, pi], 0 at front (-Y)
        u = 0.5 + angle / (2.0 * math.pi)
        v = 0.05 + 0.90 * ((z - z_min) / z_span)
        base_uv[vid] = (u, v)

    tverts: list[tuple[float, float, float]] = [(base_uv[i][0], base_uv[i][1], 0.0) for i in range(len(verts))]
    wrapped_cache: dict[int, int] = {}
    tfaces: list[tuple[int, int, int, int]] = []

    for fid, a, b, c in faces:
        us = [tverts[a][0], tverts[b][0], tverts[c][0]]
        if max(us) - min(us) > 0.5:
            tri_tv = []
            for vid in (a, b, c):
                u, v, w = tverts[vid]
                if u < 0.5:
                    if vid not in wrapped_cache:
                        wrapped_cache[vid] = len(tverts)
                        tverts.append((u + 1.0, v, 0.0))
                    tri_tv.append(wrapped_cache[vid])
                else:
                    tri_tv.append(vid)
            tfaces.append((fid, tri_tv[0], tri_tv[1], tri_tv[2]))
        else:
            tfaces.append((fid, a, b, c))

    tvert_lines = [f"\t\t*MESH_NUMTVERTEX {len(tverts)}", "\t\t*MESH_TVERTLIST {"]
    for idx, (u, v, w) in enumerate(tverts):
        tvert_lines.append(f"\t\t\t*MESH_TVERT {idx:4d}\t{u:.4f}\t{v:.4f}\t{w:.4f}")
    tvert_lines.append("\t\t}")

    tface_lines = [f"\t\t*MESH_NUMTVFACES {len(tfaces)}", "\t\t*MESH_TFACELIST {"]
    for fid, ta, tb, tc in tfaces:
        tface_lines.append(f"\t\t\t*MESH_TFACE {fid:4d}\t{ta}\t{tb}\t{tc}")
    tface_lines.append("\t\t}")

    pattern = re.compile(
        r'\t\t\*MESH_NUMTVERTEX\s+\d+\s*\*MESH_TVERTLIST\s*\{.*?\}\s*\*MESH_NUMTVFACES\s+\d+\s*\*MESH_TFACELIST\s*\{.*?\}',
        re.S,
    )
    replacement = "\n".join(tvert_lines + tface_lines)
    new_head_blk, count = pattern.subn(replacement, head_blk, count=1)
    if count != 1:
        raise RuntimeError(f"Failed to replace UV block in head (count={count})")

    ase_path.write_text(text[:start] + new_head_blk + text[end:], encoding="utf-8")


def align_portrait_to_uv(portrait_id: int) -> Image.Image:
    spec = PORTRAIT_SPECS[portrait_id]
    img = Image.open(DEFAULT_BRAIN_DIR / spec["file"]).convert("RGB")
    w, h = img.size

    # Source landmarks in pixels
    le_sx, le_sy = spec["le"][0] * w, spec["le"][1] * h
    re_sx, re_sy = spec["re"][0] * w, spec["re"][1] * h
    eye_cx_s = 0.5 * (le_sx + re_sx)
    eye_cy_s = 0.5 * (le_sy + re_sy)
    eye_dx_s = re_sx - le_sx
    mouth_ys = spec["mouth_y"] * h

    # Desired landmarks in 1024x1024 cylindrical UV map
    eye_cx_t = 0.5 * (TARGET_LE[0] + TARGET_RE[0])  # 512.0
    eye_cy_t = TARGET_LE[1]  # 468.0
    eye_dx_t = TARGET_RE[0] - TARGET_LE[0]  # 136.0

    sx = eye_dx_s / eye_dx_t
    sy = (mouth_ys - eye_cy_s) / (TARGET_MOUTH_Y - eye_cy_t)

    # Inverse affine matrix (dest -> src): x_s = a*x_t + c, y_s = e*y_t + f
    a = sx
    c = eye_cx_s - a * eye_cx_t
    e = sy
    f = eye_cy_s - e * eye_cy_t

    aligned = img.transform(
        (TARGET_SIZE, TARGET_SIZE),
        Image.Transform.AFFINE,
        (a, 0.0, c, 0.0, e, f),
        resample=Image.Resampling.BICUBIC,
    )

    # Match cheek skin tone smoothly toward skin0{id}.png while retaining contrast/highlights
    cbox = (
        int(TARGET_SIZE * 0.40),
        int(TARGET_SIZE * 0.53),
        int(TARGET_SIZE * 0.44),
        int(TARGET_SIZE * 0.58),
    )
    cheek_mean = ImageStat.Stat(aligned.crop(cbox)).mean
    target_rgb = TARGET_SKIN_RGB[portrait_id]
    # Soft color transfer (75% match to body skin0x so neck/body seams vanish without flattening features)
    r_gain = (0.25 + 0.75 * (target_rgb[0] / max(1.0, cheek_mean[0])))
    g_gain = (0.25 + 0.75 * (target_rgb[1] / max(1.0, cheek_mean[1])))
    b_gain = (0.25 + 0.75 * (target_rgb[2] / max(1.0, cheek_mean[2])))

    r, g, b = aligned.split()
    r = r.point(lambda p: clamp_u8(p * r_gain))
    g = g.point(lambda p: clamp_u8(p * g_gain))
    b = b.point(lambda p: clamp_u8(p * b_gain))
    return Image.merge("RGB", (r, g, b))


def build_base_uv_face(skin_id: int) -> Image.Image:
    if skin_id in (1, 3, 4):
        face_src = align_portrait_to_uv(skin_id)
    else:
        # Skin 2 (Mediterranean / Turkish warm olive-tan): blend aligned Portrait 1 & Portrait 3, matched to skin02
        p1 = align_portrait_to_uv(1)
        p3 = align_portrait_to_uv(3)
        face_src = Image.blend(p1, p3, 0.46)
        cbox = (
            int(TARGET_SIZE * 0.40),
            int(TARGET_SIZE * 0.53),
            int(TARGET_SIZE * 0.44),
            int(TARGET_SIZE * 0.58),
        )
        cm = ImageStat.Stat(face_src.crop(cbox)).mean
        tr = TARGET_SKIN_RGB[2]
        r, g, b = face_src.split()
        r = r.point(lambda p: clamp_u8(p * (0.20 + 0.80 * tr[0] / max(1.0, cm[0]))))
        g = g.point(lambda p: clamp_u8(p * (0.20 + 0.80 * tr[1] / max(1.0, cm[1]))))
        b = b.point(lambda p: clamp_u8(p * (0.20 + 0.80 * tr[2] / max(1.0, cm[2]))))
        face_src = Image.merge("RGB", (r, g, b))

    # Seamless skin backdrop matched to skin0x.png (for back of skull, sides, and neck base)
    tr = tuple(clamp_u8(c) for c in TARGET_SKIN_RGB[skin_id])
    base = Image.new("RGB", (TARGET_SIZE, TARGET_SIZE), tr)

    # Subtle realistic skin pore/tone noise across entire head/neck so back & sides aren't flat
    rng = random.Random(100 + skin_id)
    grain = Image.new("RGB", (256, 256), tr)
    gpx = grain.load()
    for y in range(256):
        for x in range(256):
            d = rng.randint(-6, 6)
            gpx[x, y] = (clamp_u8(tr[0] + d), clamp_u8(tr[1] + d), clamp_u8(tr[2] + d))
    grain = grain.resize((TARGET_SIZE, TARGET_SIZE), Image.Resampling.BILINEAR)
    base = Image.blend(base, grain, 0.45)

    # Gentle cylindrical shading: darker neck under jaw, hair shadow at crown/back of skull
    shade = Image.new("RGBA", (TARGET_SIZE, TARGET_SIZE), (0, 0, 0, 0))
    sdraw = ImageDraw.Draw(shade)
    dark_tone = tuple(clamp_u8(c * 0.72) for c in tr)
    hair_tone = (26, 22, 20) if skin_id >= 2 else (62, 46, 36)
    # Soft under-chin / neck AO shadow transitioning back to pure skin0x at y > 920
    sdraw.ellipse([280, 690, 744, 860], fill=(*dark_tone, 115))
    # Subtle side-of-head hairline / temple contour around ears (u=0.25 -> 256, u=0.75 -> 768)
    for ex in (256, 768):
        sdraw.ellipse([ex - 26, 445, ex + 26, 560], fill=(*dark_tone, 95))
        sdraw.ellipse([ex - 12, 465, ex + 12, 540], fill=(clamp_u8(tr[0] * 0.56), clamp_u8(tr[1] * 0.54), clamp_u8(tr[2] * 0.52), 115))
    # Soft hair root tint along top crown & back of head (keeps hairlines natural under 3D hair meshes)
    sdraw.rectangle([0, 0, TARGET_SIZE, 220], fill=(*hair_tone, 90))
    sdraw.rectangle([0, 220, 230, 520], fill=(*hair_tone, 55))
    sdraw.rectangle([794, 220, TARGET_SIZE, 520], fill=(*hair_tone, 55))
    shade = shade.filter(ImageFilter.GaussianBlur(28))
    base = Image.alpha_composite(base.convert("RGBA"), shade).convert("RGB")

    # Feathered anatomical face mask so the real photo portrait blends seamlessly into skin backdrop
    mask = Image.new("L", (TARGET_SIZE, TARGET_SIZE), 0)
    mdraw = ImageDraw.Draw(mask)
    # Cover forehead (y~285) through eyes/cheeks/mouth/chin (y~760) horizontally u=[0.30..0.70]
    mdraw.ellipse([300, 285, 724, 785], fill=255)
    # Taper jaw & neck slightly narrower
    mdraw.ellipse([360, 560, 664, 835], fill=235)
    mask = mask.filter(ImageFilter.GaussianBlur(42))

    blended = Image.composite(face_src, base, mask)
    # Mild crispness boost so facial features read sharply on pitch & replays
    blended = ImageEnhance.Contrast(blended).enhance(1.06)
    blended = ImageEnhance.Sharpness(blended).enhance(1.18)
    return blended


def apply_facial_hair(img: Image.Image, skin_id: int, style: str) -> Image.Image:
    if style == "clean":
        return img

    rng = random.Random(skin_id * 97 + hash(style) % 1000)
    hair_rgb = (24, 20, 18) if skin_id >= 3 else (46, 36, 28)

    # Soft shaded base layer
    base_shade = Image.new("RGBA", (TARGET_SIZE, TARGET_SIZE), (0, 0, 0, 0))
    bdraw = ImageDraw.Draw(base_shade)

    # Fine follicle grain layer (softened with subtle 0.9px blur so it blends like real facial hair)
    bristle = Image.new("RGBA", (TARGET_SIZE, TARGET_SIZE), (0, 0, 0, 0))
    hdraw = ImageDraw.Draw(bristle)

    if style == "stubble":
        bdraw.chord([358, 535, 666, 775], start=0, end=180, fill=(*hair_rgb, 42))
        bdraw.rounded_rectangle([464, 588, 560, 616], radius=10, fill=(*hair_rgb, 38))
        n_hairs, alpha_range, h_len = 5200, (18, 48), (1, 2)
    elif style == "beard":
        bdraw.chord([352, 520, 672, 790], start=0, end=180, fill=(*hair_rgb, 118))
        bdraw.rounded_rectangle([456, 584, 568, 618], radius=10, fill=(*hair_rgb, 110))
        n_hairs, alpha_range, h_len = 9500, (30, 82), (2, 4)
    else:  # goatee
        bdraw.ellipse([448, 588, 576, 770], fill=(*hair_rgb, 108))
        n_hairs, alpha_range, h_len = 4200, (32, 85), (2, 4)

    # Clear mouth area before blurring base shadow
    bdraw.ellipse([454, 614, 570, 658], fill=(0, 0, 0, 0))
    base_shade = base_shade.filter(ImageFilter.GaussianBlur(18))

    for _ in range(n_hairs):
        if style == "goatee":
            x = int(rng.gauss(512, 26))
            y = rng.randint(592, 762)
            if 458 <= x <= 566 and 615 <= y <= 656:
                continue
        else:
            x = rng.randint(355, 669)
            y = rng.randint(525, 782)
            nx = (x - 512) / 156.0
            ny = (y - 618) / 164.0
            if nx * nx + ny * ny > 1.0:
                continue
            # Taper upper cheek edge smoothly downward toward jawline
            cheek_cut = 540 + int(62 * math.exp(-((x - 512) / 92.0) ** 2))
            if y < cheek_cut and not (456 <= x <= 568 and 584 <= y <= 618):
                continue
            if 454 <= x <= 570 and 614 <= y <= 658:
                continue
            if 480 <= x <= 544 and 545 <= y <= 586:
                continue
        a = rng.randint(*alpha_range)
        dx = rng.randint(-1, 1)
        dy = rng.randint(*h_len)
        hdraw.line([(x, y), (x + dx, y + dy)], fill=(*hair_rgb, a), width=1)

    bristle = bristle.filter(ImageFilter.GaussianBlur(0.85))
    combined = Image.alpha_composite(base_shade, bristle)
    return Image.alpha_composite(img.convert("RGBA"), combined).convert("RGB")


def main() -> None:
    repo = Path(__file__).resolve().parent.parent
    ase_path = repo / "data" / "media" / "objects" / "players" / "models" / "fullbody.ase"
    remap_head_uvs(ase_path)

    faces_dir = repo / "data" / "media" / "objects" / "players" / "textures" / "faces"
    faces_dir.mkdir(parents=True, exist_ok=True)
    for skin_id in range(1, 5):
        base_face = build_base_uv_face(skin_id)
        for style in FACIAL_STYLES:
            out_path = faces_dir / f"face0{skin_id}_{style}.png"
            styled = apply_facial_hair(base_face, skin_id, style)
            styled.save(out_path, "PNG", optimize=True)
    print(f"Generated {4 * len(FACIAL_STYLES)} photorealistic 1024x1024 face textures in {faces_dir}")


if __name__ == "__main__":
    main()
