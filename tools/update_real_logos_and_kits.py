#!/usr/bin/env python3
"""Download official league & club logos from Wikipedia and generate authentic kits."""

import io
import os
import sqlite3
import time
from typing import Dict, List, Optional, Tuple

import requests
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer"
DB_DIR = os.path.join(ROOT, "data", "databases", "default")
DB_PATH = os.path.join(DB_DIR, "database.sqlite")
CACHE_DIR = os.path.join(ROOT, "tools", ".logo_cache")
PREVIEW_DIR = r"C:\Users\SaidNurs\.gemini\antigravity\brain\aadbe33c-9519-4852-9f5a-768875499b10\scratch"

HEADERS = {
    "User-Agent": "LeagueSoccerAssetUpdater/1.0 (https://github.com/awest813/League-Soccer; educational-open-source)"
}

# (key, wiki_lang, wiki_file_title, relative_output_path, label)
LOGO_SPECS: List[Tuple[str, str, str, str, str]] = [
    # Leagues (7)
    ("lg_superlig", "tr", "Dosya:Trendyol Süper Lig logo dikey.svg", "images_competitions/superlig.png", "Trendyol Süper Lig"),
    ("lg_premierleague", "en", "File:Premier League Logo.svg", "images_competitions/premierleague.png", "Premier League"),
    ("lg_bundesliga", "en", "File:Bundesliga logo (2017).svg", "images_competitions/1bundesliga.png", "Bundesliga"),
    ("lg_eredivisie", "en", "File:VriendenLoterij Eredivisie Logo.png", "images_competitions/eredivisie.png", "Eredivisie"),
    ("lg_laliga", "en", "File:LaLiga EA Sports 2023 Vertical Logo.svg", "images_competitions/primeradivision.png", "La Liga"),
    ("lg_seriea", "en", "File:Serie A ENILIVE logo.svg", "images_competitions/seriea.png", "Serie A"),
    ("lg_ligue1", "en", "File:Logo Ligue 1 McDonald's 2024.svg", "images_competitions/ligue1.png", "Ligue 1"),
    # Premier League (5)
    ("arsenal", "en", "File:Arsenal FC.svg", "images_teams/premierleague/arsenal_logo.png", "Arsenal"),
    ("manchesterunited", "en", "File:Manchester United FC crest.svg", "images_teams/premierleague/manchesterunited_logo.png", "Man United"),
    ("mancity", "en", "File:Manchester City FC badge.svg", "images_teams/premierleague/mancity_logo.png", "Man City"),
    ("liverpool", "en", "File:Liverpool FC.svg", "images_teams/premierleague/liverpool_logo.png", "Liverpool"),
    ("chelsea", "en", "File:Chelsea FC.svg", "images_teams/premierleague/chelsea_logo.png", "Chelsea"),
    # Bundesliga (3)
    ("bayernmunich", "en", "File:FC Bayern München logo (2024).svg", "images_teams/1bundesliga/bayernmunich_logo.png", "Bayern Munich"),
    ("borussiadortmund", "en", "File:Borussia Dortmund logo.svg", "images_teams/1bundesliga/borussiadortmund_logo.png", "Dortmund"),
    ("bayerleverkusen", "en", "File:Bayer 04 Leverkusen logo.svg", "images_teams/1bundesliga/bayerleverkusen_logo.png", "Leverkusen"),
    # Eredivisie (2)
    ("afcajax", "en", "File:Logo AFC Ajax (1928-1991, 2025-).png", "images_teams/eredivisie/afcajax_logo.png", "Ajax"),
    ("psv", "en", "File:PSV Eindhoven.svg", "images_teams/eredivisie/psv_logo.png", "PSV"),
    # La Liga (3)
    ("fcbarcelona", "en", "File:FC Barcelona (crest).svg", "images_teams/primeradivision/fcbarcelona_logo.png", "Barcelona"),
    ("realmadrid", "en", "File:Real Madrid CF.svg", "images_teams/primeradivision/realmadrid_logo.png", "Real Madrid"),
    ("atleticomadrid", "en", "File:Atletico Madrid Logo 2024.svg", "images_teams/primeradivision/atleticomadrid_logo.png", "Atlético Madrid"),
    # Trendyol Süper Lig (4)
    ("galatasaray", "en", "File:Galatasaray S.K. Logo 2026 5-stars.svg", "images_teams/superlig/galatasaray_logo.png", "Galatasaray"),
    ("fenerbahce", "en", "File:Fenerbahçe.svg", "images_teams/superlig/fenerbahce_logo.png", "Fenerbahçe"),
    ("besiktas", "en", "File:BesiktasJK-Logo.svg", "images_teams/superlig/besiktas_logo.png", "Beşiktaş"),
    ("trabzonspor", "en", "File:Trabzonspor Amblem.svg", "images_teams/superlig/trabzonspor_logo.png", "Trabzonspor"),
    # Serie A (4)
    ("intermilan", "en", "File:FC Internazionale Milano 2021.svg", "images_teams/seriea/intermilan_logo.png", "Inter Milan"),
    ("acmilan", "en", "File:Logo of AC Milan.svg", "images_teams/seriea/acmilan_logo.png", "AC Milan"),
    ("juventus", "en", "File:Juventus FC - logo black (Italy, 2020).svg", "images_teams/seriea/juventus_logo.png", "Juventus"),
    ("napoli", "en", "File:SSC Napoli 2025 (white and azure).svg", "images_teams/seriea/napoli_logo.png", "Napoli"),
    # Ligue 1 (1)
    ("psg", "en", "File:Paris Saint-Germain F.C..svg", "images_teams/ligue1/psg_logo.png", "PSG"),
]


def fetch_with_retry(session: requests.Session, url: str, params=None, retries: int = 4) -> requests.Response:
    for attempt in range(retries):
        resp = session.get(url, params=params, headers=HEADERS, timeout=25)
        if resp.status_code == 200:
            return resp
        if resp.status_code in (429, 500, 502, 503, 504):
            wait = 1.5 * (attempt + 1)
            print(f"  Retry {attempt+1}/{retries} after HTTP {resp.status_code} (sleep {wait}s): {url}")
            time.sleep(wait)
            continue
        resp.raise_for_status()
    raise RuntimeError(f"Failed after {retries} retries: {url}")


def download_all_raw_logos() -> Dict[str, Image.Image]:
    os.makedirs(CACHE_DIR, exist_ok=True)
    session = requests.Session()
    raw_images: Dict[str, Image.Image] = {}

    # Identify uncached items
    missing_by_wiki: Dict[str, List[Tuple[str, str, str, str, str]]] = {"en": [], "tr": []}
    for spec in LOGO_SPECS:
        key, wiki, title, _, _ = spec
        cache_path = os.path.join(CACHE_DIR, f"{key}.png")
        if os.path.exists(cache_path):
            with Image.open(cache_path) as im:
                raw_images[key] = im.convert("RGBA")
        else:
            missing_by_wiki[wiki].append(spec)

    # Batch query imageinfo per wiki
    for wiki, specs in missing_by_wiki.items():
        if not specs:
            continue
        titles = "|".join(s[2] for s in specs)
        api_url = f"https://{wiki}.wikipedia.org/w/api.php"
        resp = fetch_with_retry(
            session,
            api_url,
            params={
                "action": "query",
                "titles": titles,
                "prop": "imageinfo",
                "iiprop": "url|mime",
                "iiurlwidth": 512,
                "format": "json",
            },
        )
        data = resp.json().get("query", {})
        # Map normalized titles back
        norm_map = {n["from"]: n["to"] for n in data.get("normalized", [])}
        url_by_title: Dict[str, str] = {}
        for _, pg in data.get("pages", {}).items():
            ii = pg.get("imageinfo", [])
            if ii:
                # Prefer rendered PNG thumburl (for SVGs or oversized PNGs); fall back to url
                dl_url = ii[0].get("thumburl") or ii[0].get("url")
                if dl_url:
                    url_by_title[pg["title"]] = dl_url

        for key, _, title, _, label in specs:
            norm_title = norm_map.get(title, title)
            dl_url = url_by_title.get(norm_title) or url_by_title.get(title)
            if not dl_url:
                raise RuntimeError(f"No download URL found for {key} ({title})")
            time.sleep(0.25)
            img_resp = fetch_with_retry(session, dl_url)
            im = Image.open(io.BytesIO(img_resp.content)).convert("RGBA")
            cache_path = os.path.join(CACHE_DIR, f"{key}.png")
            im.save(cache_path, "PNG")
            raw_images[key] = im
            print(f"Downloaded {key:18s} <- {label} ({im.size})")

    return raw_images


def crop_to_content(im: Image.Image) -> Image.Image:
    im = im.convert("RGBA")
    bbox = im.getbbox()
    if bbox:
        return im.crop(bbox)
    return im


def invert_monochrome_to_white(im: Image.Image) -> Image.Image:
    r, g, b, a = im.split()
    white = Image.new("L", im.size, 255)
    return Image.merge("RGBA", (white, white, white, a))


def dark_pixel_fraction(im: Image.Image) -> float:
    pixels = im.getdata()
    opaque = 0
    dark = 0
    for r, g, b, a in pixels:
        if a > 48:
            opaque += 1
            lum = 0.299 * r + 0.587 * g + 0.114 * b
            if lum < 65:
                dark += 1
    if opaque == 0:
        return 0.0
    return dark / opaque


def add_soft_white_halo(canvas: Image.Image, halo_alpha: int = 185) -> Image.Image:
    _, _, _, alpha = canvas.split()
    # Crisp 2px dilated edge + soft Gaussian outer glow behind logo
    edge_alpha = alpha.filter(ImageFilter.MaxFilter(5))
    glow_alpha = alpha.filter(ImageFilter.GaussianBlur(radius=4))
    combined = ImageChops.lighter(
        edge_alpha.point(lambda p: int(p * 0.72)),
        glow_alpha.point(lambda p: int(p * (halo_alpha / 255.0))),
    )
    white_sil = Image.merge(
        "RGBA",
        (
            Image.new("L", canvas.size, 255),
            Image.new("L", canvas.size, 255),
            Image.new("L", canvas.size, 255),
            combined,
        ),
    )
    return Image.alpha_composite(white_sil, canvas)


def make_ui_logo(raw_im: Image.Image, key: str) -> Tuple[Image.Image, Image.Image]:
    cropped = crop_to_content(raw_im)
    kit_crest = cropped.copy()

    # Juventus official SVG is monochrome black; render pure white on dark navy UI
    ui_src = invert_monochrome_to_white(cropped) if key == "juventus" else cropped

    # Fit inside 224x224 keeping aspect ratio centered on 256x256
    w, h = ui_src.size
    scale = min(224.0 / max(1, w), 224.0 / max(1, h))
    nw = max(1, int(round(w * scale)))
    nh = max(1, int(round(h * scale)))
    resized = ui_src.resize((nw, nh), Image.Resampling.LANCZOS)

    canvas = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    canvas.paste(resized, ((256 - nw) // 2, (256 - nh) // 2), resized)

    # Dark-UI readability check
    force_halo_keys = {
        "lg_premierleague",
        "lg_superlig",
        "lg_eredivisie",
        "lg_ligue1",
        "lg_bundesliga",
        "lg_laliga",
        "afcajax",
        "tottenham",
        "besiktas",
    }
    frac = dark_pixel_fraction(canvas)
    if key != "juventus" and (key in force_halo_keys or frac >= 0.25):
        halo = 200 if key in {"lg_premierleague", "lg_eredivisie", "afcajax", "lg_ligue1"} else 170
        canvas = add_soft_white_halo(canvas, halo_alpha=halo)

    return canvas, kit_crest


def update_database():
    conn = sqlite3.connect(DB_PATH)
    cur = conn.cursor()
    cur.execute("UPDATE leagues SET name = ? WHERE id = 5", ("Trendyol Süper Lig",))
    color_updates = [
        (1, "255, 255, 255", "210, 18, 46"),   # Ajax
        (2, "239, 1, 7", "255, 255, 255"),     # Arsenal
        (3, "165, 0, 68", "0, 77, 152"),       # Barcelona
        (4, "220, 5, 45", "255, 255, 255"),    # Bayern Munich
        (5, "253, 225, 0", "18, 18, 18"),      # Borussia Dortmund
        (6, "218, 41, 28", "255, 255, 255"),   # Manchester United
        (7, "224, 24, 34", "255, 255, 255"),   # PSV Eindhoven
        (8, "250, 250, 250", "25, 35, 85"),    # Real Madrid
    ]
    for tid, c1, c2 in color_updates:
        cur.execute("UPDATE teams SET color1 = ?, color2 = ? WHERE id = ?", (c1, c2, tid))
    conn.commit()
    conn.close()


# ==============================================================================
# Kit UV Layout & Generator (1024x1024 RGB PNG, matches UVW.png)
# ==============================================================================
# Front shirt UV: x 4..507, y 4..419 (torso x 108..404, L sleeve x 4..108 y 4..165, R sleeve x 404..507 y 4..165)
# Back  shirt UV: x 516..1019, y 4..419 (torso x 620..916, sleeves x 516..620 & 916..1019 y 4..165)
# Front shorts UV: x 108..404, y 420..579
# Back  shorts UV: x 620..916, y 420..579
# Socks UV: left x 6..272 y 585..769; right x 284..550 y 585..769

def _luminance(rgb: Tuple[int, int, int]) -> float:
    return 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]


def _clamp_rgb(c: Tuple[float, float, float]) -> Tuple[int, int, int]:
    return (max(0, min(255, int(round(c[0])))),
            max(0, min(255, int(round(c[1])))),
            max(0, min(255, int(round(c[2])))))


def _darken(rgb: Tuple[int, int, int], factor: float) -> Tuple[int, int, int]:
    return _clamp_rgb((rgb[0] * factor, rgb[1] * factor, rgb[2] * factor))


def _lighten(rgb: Tuple[int, int, int], amount: float) -> Tuple[int, int, int]:
    return _clamp_rgb((
        rgb[0] + (255 - rgb[0]) * amount,
        rgb[1] + (255 - rgb[1]) * amount,
        rgb[2] + (255 - rgb[2]) * amount,
    ))


def build_uv_mask_and_shading() -> Tuple[Image.Image, Image.Image]:
    """Precompute exact UV island alpha mask and subtle cloth fold/seam shading."""
    mask = Image.new("L", (1024, 1024), 0)
    md = ImageDraw.Draw(mask)
    # Shirt front & back (covers full sleeve+torso bounding polygon cleanly with 4px bleed)
    md.rectangle([3, 3, 508, 168], fill=255)
    md.rectangle([106, 3, 406, 420], fill=255)
    md.rectangle([515, 3, 1020, 168], fill=255)
    md.rectangle([618, 3, 918, 420], fill=255)
    # Shorts
    md.rectangle([106, 420, 406, 580], fill=255)
    md.rectangle([618, 420, 918, 580], fill=255)
    # Socks
    md.rectangle([5, 584, 273, 771], fill=255)
    md.rectangle([283, 584, 551, 771], fill=255)

    # Subtle fabric shading multiplier (1.0 = neutral, ~0.88 near side/waist seams + faint mesh)
    shade = Image.new("L", (1024, 1024), 255)
    sd = ImageDraw.Draw(shade)
    # Side torso gentle depth gradient
    for dx in range(28):
        val = int(230 + dx * (25 / 28))
        sd.line([(108 + dx, 4), (108 + dx, 419)], fill=val)
        sd.line([(403 - dx, 4), (403 - dx, 419)], fill=val)
        sd.line([(620 + dx, 4), (620 + dx, 419)], fill=val)
        sd.line([(915 - dx, 4), (915 - dx, 419)], fill=val)
    # Waist & short-hem subtle stitch shadow
    for dy in range(10):
        val = int(232 + dy * 2)
        sd.line([(108, 419 - dy), (404, 419 - dy)], fill=val)
        sd.line([(620, 419 - dy), (916, 419 - dy)], fill=val)
        sd.line([(108, 420 + dy), (404, 420 + dy)], fill=val)
        sd.line([(620, 420 + dy), (916, 420 + dy)], fill=val)
    # Underarm seam shadow
    for y in range(145, 166):
        val = 236
        sd.line([(4, y), (108, y)], fill=val)
        sd.line([(404, y), (507, y)], fill=val)
        sd.line([(516, y), (620, y)], fill=val)
        sd.line([(916, y), (1019, y)], fill=val)
    # Faint micro-weave every 4px
    for y in range(4, 770, 4):
        sd.line([(4, y), (1019, y)], fill=251)

    return mask, shade


UV_MASK, FABRIC_SHADE = build_uv_mask_and_shading()


def draw_stripes(draw: ImageDraw.ImageDraw, x0: int, y0: int, x1: int, y1: int,
                 c1: Tuple[int, int, int], c2: Tuple[int, int, int], count: int = 5):
    w = x1 - x0
    stripe_w = w / count
    for i in range(count):
        sx0 = int(round(x0 + i * stripe_w))
        sx1 = int(round(x0 + (i + 1) * stripe_w))
        col = c1 if i % 2 == 0 else c2
        draw.rectangle([sx0, y0, sx1, y1], fill=col)


def draw_pinstripes(draw: ImageDraw.ImageDraw, x0: int, y0: int, x1: int, y1: int,
                    col: Tuple[int, int, int], step: int = 24, width: int = 2):
    cx = (x0 + x1) // 2
    for offset in range(0, (x1 - x0) // 2, step):
        for sx in (cx - offset, cx + offset) if offset > 0 else (cx,):
            draw.rectangle([sx - width // 2, y0, sx + width // 2, y1], fill=col)


def draw_hoops(draw: ImageDraw.ImageDraw, x0: int, y0: int, x1: int, y1: int,
               col: Tuple[int, int, int], step: int = 48, thickness: int = 10):
    for y in range(y0 + 36, y1 - 20, step):
        draw.rectangle([x0, y, x1, y + thickness], fill=col)


def draw_sash(draw: ImageDraw.ImageDraw, x0: int, y0: int, x1: int, y1: int,
              col: Tuple[int, int, int], thickness: int = 44):
    draw.polygon([(x0 + 25, y0), (x0 + 25 + thickness, y0), (x1 - 20, y1), (x1 - 20 - thickness, y1)], fill=col)


def draw_collar_and_cuffs(draw: ImageDraw.ImageDraw, collar_col: Tuple[int, int, int],
                          trim_col: Optional[Tuple[int, int, int]] = None,
                          cuff_col: Optional[Tuple[int, int, int]] = None,
                          shoulder_stripes: Optional[Tuple[int, int, int]] = None,
                          vneck: bool = False):
    cuff = cuff_col or collar_col
    # Inner neck opening (dark skin/shadow inside collar)
    neck_hole = _darken(collar_col, 0.45) if _luminance(collar_col) < 90 else (35, 35, 42)
    if vneck:
        # Outer V-collar ring
        draw.polygon([(198, 4), (314, 4), (274, 52), (256, 60), (238, 52)], fill=collar_col)
        if trim_col:
            draw.line([(204, 4), (242, 46), (256, 53), (270, 46), (308, 4)], fill=trim_col, width=3)
        draw.polygon([(214, 4), (298, 4), (266, 36), (256, 40), (246, 36)], fill=neck_hole)
    else:
        # Crew neck
        draw.ellipse([202, -34, 310, 56], fill=collar_col)
        if trim_col:
            draw.arc([205, -31, 307, 53], start=0, end=180, fill=trim_col, width=3)
        draw.ellipse([215, -24, 297, 42], fill=neck_hole)

    # Back neck collar
    draw.ellipse([716, -24, 820, 28], fill=collar_col)
    if trim_col:
        draw.arc([719, -21, 817, 25], start=0, end=180, fill=trim_col, width=3)
    draw.ellipse([728, -18, 808, 16], fill=neck_hole)

    # Sleeve cuffs (outer edge of sleeves in UV)
    draw.rectangle([4, 4, 21, 165], fill=cuff)
    draw.rectangle([490, 4, 507, 165], fill=cuff)
    draw.rectangle([516, 4, 533, 165], fill=cuff)
    draw.rectangle([1002, 4, 1019, 165], fill=cuff)
    if trim_col:
        draw.rectangle([21, 4, 25, 165], fill=trim_col)
        draw.rectangle([486, 4, 490, 165], fill=trim_col)
        draw.rectangle([533, 4, 537, 165], fill=trim_col)
        draw.rectangle([998, 4, 1002, 165], fill=trim_col)

    # Optional 3 Adidas-style shoulder stripes along top of sleeves
    if shoulder_stripes:
        for sy in (10, 20, 30):
            draw.rectangle([22, sy, 128, sy + 5], fill=shoulder_stripes)
            draw.rectangle([384, sy, 489, sy + 5], fill=shoulder_stripes)
            draw.rectangle([534, sy, 640, sy + 5], fill=shoulder_stripes)
            draw.rectangle([896, sy, 1001, sy + 5], fill=shoulder_stripes)


def draw_shorts(draw: ImageDraw.ImageDraw, base: Tuple[int, int, int],
                side_stripe: Optional[Tuple[int, int, int]] = None,
                hem_trim: Optional[Tuple[int, int, int]] = None):
    draw.rectangle([106, 420, 406, 580], fill=base)
    draw.rectangle([618, 420, 918, 580], fill=base)
    # Waistband subtle contrast
    wb = _darken(base, 0.88) if _luminance(base) > 40 else _lighten(base, 0.08)
    draw.rectangle([106, 420, 406, 434], fill=wb)
    draw.rectangle([618, 420, 918, 434], fill=wb)
    if side_stripe:
        draw.rectangle([108, 420, 122, 579], fill=side_stripe)
        draw.rectangle([390, 420, 404, 579], fill=side_stripe)
        draw.rectangle([620, 420, 634, 579], fill=side_stripe)
        draw.rectangle([902, 420, 916, 579], fill=side_stripe)
    if hem_trim:
        draw.rectangle([106, 570, 406, 579], fill=hem_trim)
        draw.rectangle([618, 570, 918, 579], fill=hem_trim)


def draw_socks(draw: ImageDraw.ImageDraw, base: Tuple[int, int, int],
               top_band: Optional[Tuple[int, int, int]] = None,
               hoop_col: Optional[Tuple[int, int, int]] = None):
    draw.rectangle([5, 584, 273, 771], fill=base)
    draw.rectangle([283, 584, 551, 771], fill=base)
    band = top_band or base
    draw.rectangle([5, 584, 273, 622], fill=band)
    draw.rectangle([283, 584, 551, 622], fill=band)
    if hoop_col:
        draw.rectangle([5, 626, 273, 638], fill=hoop_col)
        draw.rectangle([283, 626, 551, 638], fill=hoop_col)
        draw.rectangle([5, 670, 273, 682], fill=hoop_col)
        draw.rectangle([283, 670, 551, 682], fill=hoop_col)


def place_crest_on_kit(canvas: Image.Image, crest_raw: Image.Image, cx: int, cy: int, max_dim: int,
                       is_dark_bg: bool, add_contrast_edge: bool, key: str):
    src = crest_raw
    if key == "juventus" and is_dark_bg:
        src = invert_monochrome_to_white(src)
    w, h = src.size
    sc = min(max_dim / max(1, w), max_dim / max(1, h))
    nw, nh = max(1, int(round(w * sc))), max(1, int(round(h * sc)))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    if add_contrast_edge:
        resized = add_soft_white_halo(resized, halo_alpha=155)
    canvas.paste(resized, (cx - nw // 2, cy - nh // 2), resized)


def create_kit_image(spec: dict, crest_raw: Image.Image, key: str) -> Image.Image:
    base = spec["shirt"]
    sec = spec.get("sec", base)
    acc = spec.get("acc", sec)
    pattern = spec.get("pattern", "solid")
    sleeves = spec.get("sleeves", None)
    collar = spec.get("collar", acc)
    cuff = spec.get("cuff", acc)
    trim = spec.get("trim", None)
    sh_stripes = spec.get("shoulder_stripes", None)
    vneck = spec.get("vneck", False)

    canvas = Image.new("RGBA", (1024, 1024), (0, 0, 0, 255))
    d = ImageDraw.Draw(canvas)

    # 1. Base fill for front & back shirts (plus sleeves)
    d.rectangle([4, 4, 507, 419], fill=base)
    d.rectangle([516, 4, 1019, 419], fill=base)

    # 2. Pattern on torso (or full shirt)
    if pattern == "stripes":
        cnt = spec.get("stripe_count", 5)
        draw_stripes(d, 108, 4, 404, 419, base, sec, count=cnt)
        draw_stripes(d, 620, 4, 916, 419, base, sec, count=cnt)
        # Keep center stripe color matching base if odd, fine for GetShirtColour
    elif pattern == "parcali":
        # Galatasaray iconic half-and-half front & back + alternating sleeves
        d.rectangle([108, 4, 256, 419], fill=sec)
        d.rectangle([256, 4, 404, 419], fill=base)
        d.rectangle([620, 4, 768, 419], fill=base)
        d.rectangle([768, 4, 916, 419], fill=sec)
        # Alternating sleeves
        d.rectangle([4, 4, 108, 165], fill=base)
        d.rectangle([404, 4, 507, 165], fill=sec)
        d.rectangle([516, 4, 620, 165], fill=sec)
        d.rectangle([916, 4, 1019, 165], fill=base)
    elif pattern == "center_band":
        bw = spec.get("band_w", 96)
        d.rectangle([256 - bw // 2, 4, 256 + bw // 2, 419], fill=sec)
        d.rectangle([768 - bw // 2, 4, 768 + bw // 2, 419], fill=sec)
    elif pattern == "hechter":
        # PSG: navy + wide red center band bordered by white pinstripes
        bw = 74
        pw = 8
        for cx in (256, 768):
            d.rectangle([cx - bw // 2 - pw, 4, cx + bw // 2 + pw, 419], fill=acc)
            d.rectangle([cx - bw // 2, 4, cx + bw // 2, 419], fill=sec)
    elif pattern == "pinstripes":
        draw_pinstripes(d, 108, 4, 404, 419, sec, step=22, width=3)
        draw_pinstripes(d, 620, 4, 916, 419, sec, step=22, width=3)
    elif pattern == "sash":
        draw_sash(d, 108, 4, 404, 419, sec, thickness=42)
        draw_sash(d, 620, 4, 916, 419, sec, thickness=42)
    elif pattern == "hoops":
        draw_hoops(d, 108, 4, 404, 419, sec, step=56, thickness=14)
        draw_hoops(d, 620, 4, 916, 419, sec, step=56, thickness=14)
    elif pattern == "chest_band":
        d.rectangle([108, 130, 404, 198], fill=sec)
        d.rectangle([620, 130, 916, 198], fill=sec)
        if trim:
            d.rectangle([108, 124, 404, 130], fill=trim)
            d.rectangle([108, 198, 404, 204], fill=trim)
            d.rectangle([620, 124, 916, 130], fill=trim)
            d.rectangle([620, 198, 916, 204], fill=trim)
    elif pattern == "side_panels":
        d.rectangle([108, 4, 136, 419], fill=sec)
        d.rectangle([376, 4, 404, 419], fill=acc)
        d.rectangle([620, 4, 648, 419], fill=acc)
        d.rectangle([888, 4, 916, 419], fill=sec)
    elif pattern == "tonal_diamonds":
        # Subtle tonal diagonal diamonds on torso (Leverkusen / Chelsea vibe)
        tonal = _darken(base, 0.86) if _luminance(base) > 55 else _lighten(base, 0.08)
        for y in range(20, 400, 44):
            for x in range(120, 396, 44):
                d.polygon([(x, y - 14), (x + 14, y), (x, y + 14), (x - 14, y)], fill=tonal)
        for y in range(20, 400, 44):
            for x in range(632, 908, 44):
                d.polygon([(x, y - 14), (x + 14, y), (x, y + 14), (x - 14, y)], fill=tonal)

    # 3. Override sleeves if specified (Arsenal white sleeves, Leverkusen black sleeves, etc.)
    if sleeves is not None:
        d.rectangle([4, 4, 108, 165], fill=sleeves)
        d.rectangle([404, 4, 507, 165], fill=sleeves)
        d.rectangle([516, 4, 620, 165], fill=sleeves)
        d.rectangle([916, 4, 1019, 165], fill=sleeves)

    # 4. Collar, sleeve cuffs & optional shoulder stripes
    draw_collar_and_cuffs(d, collar, trim_col=trim, cuff_col=cuff,
                          shoulder_stripes=sh_stripes, vneck=vneck)

    # 5. Shorts & socks
    draw_shorts(d, spec["shorts"],
                side_stripe=spec.get("shorts_stripe", acc),
                hem_trim=spec.get("shorts_hem", None))
    draw_socks(d, spec["socks"],
               top_band=spec.get("socks_top", acc),
               hoop_col=spec.get("socks_hoop", None))

    # 6. Apply subtle fabric fold & stitch shading before pasting crisp crests
    rgb_img = canvas.convert("RGB")
    shaded = ImageChops.multiply(rgb_img, FABRIC_SHADE.convert("RGB"))
    # Mask non-UV exterior to pure black
    black_bg = Image.new("RGB", (1024, 1024), (0, 0, 0))
    out_rgba = Image.composite(shaded, black_bg, UV_MASK).convert("RGBA")

    # 7. Stamp authentic club crest onto left chest (330, 132) & shorts (152, 524)
    chest_dark = _luminance(base) < 110 or pattern in {"stripes", "parcali"}
    shorts_dark = _luminance(spec["shorts"]) < 110
    striped = pattern in {"stripes", "parcali", "hechter", "pinstripes"}
    place_crest_on_kit(out_rgba, crest_raw, 330, 132, 54,
                       is_dark_bg=chest_dark, add_contrast_edge=(striped and key != "juventus"), key=key)
    place_crest_on_kit(out_rgba, crest_raw, 152, 524, 26,
                       is_dark_bg=shorts_dark, add_contrast_edge=False, key=key)

    return out_rgba.convert("RGB")


def get_team_kit_specs() -> Dict[str, List[dict]]:
    WHITE = (245, 246, 248)
    CREAM = (242, 236, 220)
    BLACK = (22, 23, 27)
    CHARCOAL = (44, 47, 54)
    NAVY = (14, 34, 72)
    GOLD = (214, 172, 62)

    return {
        # Trendyol Süper Lig
        "fenerbahce": [
            dict(shirt=(0, 45, 114), sec=(255, 237, 0), acc=WHITE, pattern="stripes", stripe_count=5,
                 sleeves=(0, 45, 114), collar=WHITE, cuff=(255, 237, 0), trim=(255, 237, 0),
                 shorts=(0, 45, 114), shorts_stripe=(255, 237, 0), socks=(0, 45, 114), socks_top=(255, 237, 0), socks_hoop=WHITE),
            dict(shirt=WHITE, sec=(0, 45, 114), acc=(255, 237, 0), pattern="pinstripes",
                 collar=(0, 45, 114), cuff=(0, 45, 114), trim=(255, 237, 0), vneck=True,
                 shorts=WHITE, shorts_stripe=(0, 45, 114), socks=WHITE, socks_top=(0, 45, 114), socks_hoop=(255, 237, 0)),
            dict(shirt=(10, 28, 68), sec=(22, 56, 128), acc=(255, 222, 30), pattern="tonal_diamonds",
                 collar=(255, 222, 30), cuff=(255, 222, 30), shoulder_stripes=(255, 222, 30),
                 shorts=(10, 28, 68), shorts_stripe=(255, 222, 30), socks=(10, 28, 68), socks_top=(255, 222, 30)),
        ],
        "galatasaray": [
            dict(shirt=(169, 4, 50), sec=(253, 185, 18), acc=(169, 4, 50), pattern="parcali",
                 collar=BLACK, cuff=BLACK, trim=(253, 185, 18), vneck=True,
                 shorts=WHITE, shorts_stripe=(169, 4, 50), socks=(169, 4, 50), socks_top=(253, 185, 18)),
            dict(shirt=WHITE, sec=(169, 4, 50), acc=(253, 185, 18), pattern="sash",
                 collar=(169, 4, 50), cuff=(169, 4, 50), trim=(253, 185, 18),
                 shorts=(169, 4, 50), shorts_stripe=(253, 185, 18), socks=WHITE, socks_top=(169, 4, 50), socks_hoop=(253, 185, 18)),
            dict(shirt=BLACK, sec=(169, 4, 50), acc=(253, 185, 18), pattern="side_panels",
                 collar=(253, 185, 18), cuff=(169, 4, 50), trim=(253, 185, 18),
                 shorts=BLACK, shorts_stripe=(253, 185, 18), socks=BLACK, socks_top=(169, 4, 50)),
        ],
        "besiktas": [
            dict(shirt=WHITE, sec=BLACK, acc=BLACK, pattern="solid",
                 collar=BLACK, cuff=BLACK, trim=WHITE, shoulder_stripes=BLACK, vneck=True,
                 shorts=BLACK, shorts_stripe=WHITE, socks=WHITE, socks_top=BLACK, socks_hoop=BLACK),
            dict(shirt=BLACK, sec=WHITE, acc=WHITE, pattern="stripes", stripe_count=7,
                 sleeves=BLACK, collar=BLACK, cuff=WHITE, trim=(210, 24, 34),
                 shorts=BLACK, shorts_stripe=WHITE, socks=BLACK, socks_top=WHITE),
            dict(shirt=(178, 18, 34), sec=BLACK, acc=BLACK, pattern="tonal_diamonds",
                 collar=BLACK, cuff=BLACK, shoulder_stripes=BLACK,
                 shorts=BLACK, shorts_stripe=(178, 18, 34), socks=(178, 18, 34), socks_top=BLACK),
        ],
        "trabzonspor": [
            dict(shirt=(122, 17, 45), sec=(59, 171, 224), acc=(59, 171, 224), pattern="stripes", stripe_count=5,
                 sleeves=(122, 17, 45), collar=(59, 171, 224), cuff=(59, 171, 224), trim=WHITE,
                 shorts=WHITE, shorts_stripe=(122, 17, 45), socks=(122, 17, 45), socks_top=(59, 171, 224)),
            dict(shirt=WHITE, sec=(59, 171, 224), acc=(122, 17, 45), pattern="chest_band", trim=(122, 17, 45),
                 collar=(122, 17, 45), cuff=(59, 171, 224),
                 shorts=(59, 171, 224), shorts_stripe=(122, 17, 45), socks=WHITE, socks_top=(59, 171, 224)),
            dict(shirt=(18, 30, 58), sec=(122, 17, 45), acc=(59, 171, 224), pattern="side_panels",
                 collar=(59, 171, 224), cuff=(122, 17, 45),
                 shorts=(18, 30, 58), shorts_stripe=(59, 171, 224), socks=(18, 30, 58), socks_top=(122, 17, 45)),
        ],
        # Premier League
        "arsenal": [
            dict(shirt=(239, 1, 7), sec=WHITE, acc=NAVY, pattern="solid",
                 sleeves=WHITE, collar=NAVY, cuff=NAVY, trim=WHITE, shoulder_stripes=NAVY,
                 shorts=WHITE, shorts_stripe=(239, 1, 7), socks=(239, 1, 7), socks_top=WHITE, socks_hoop=WHITE),
            dict(shirt=BLACK, sec=(239, 1, 7), acc=(0, 155, 72), pattern="side_panels",
                 collar=WHITE, cuff=(239, 1, 7), trim=(0, 155, 72),
                 shorts=BLACK, shorts_stripe=WHITE, socks=BLACK, socks_top=(239, 1, 7)),
            dict(shirt=(148, 212, 232), sec=NAVY, acc=NAVY, pattern="tonal_diamonds",
                 collar=NAVY, cuff=NAVY, shoulder_stripes=NAVY,
                 shorts=NAVY, shorts_stripe=(148, 212, 232), socks=(148, 212, 232), socks_top=NAVY),
        ],
        "manchesterunited": [
            dict(shirt=(218, 41, 28), sec=WHITE, acc=WHITE, pattern="solid",
                 collar=WHITE, cuff=WHITE, shoulder_stripes=WHITE, vneck=True,
                 shorts=WHITE, shorts_stripe=BLACK, socks=BLACK, socks_top=(218, 41, 28), socks_hoop=WHITE),
            dict(shirt=(18, 44, 92), sec=(185, 200, 225), acc=WHITE, pattern="tonal_diamonds",
                 collar=WHITE, cuff=WHITE, shoulder_stripes=(185, 200, 225),
                 shorts=(18, 44, 92), shorts_stripe=WHITE, socks=(18, 44, 92), socks_top=WHITE),
            dict(shirt=CREAM, sec=BLACK, acc=(218, 41, 28), pattern="chest_band", trim=(218, 41, 28),
                 collar=BLACK, cuff=(218, 41, 28),
                 shorts=BLACK, shorts_stripe=CREAM, socks=CREAM, socks_top=BLACK),
        ],
        "mancity": [
            dict(shirt=(108, 171, 221), sec=NAVY, acc=WHITE, pattern="tonal_diamonds",
                 collar=WHITE, cuff=NAVY, trim=WHITE, vneck=True,
                 shorts=WHITE, shorts_stripe=(108, 171, 221), socks=(108, 171, 221), socks_top=NAVY),
            dict(shirt=(18, 36, 74), sec=(228, 238, 40), acc=(228, 238, 40), pattern="stripes", stripe_count=7,
                 sleeves=(18, 36, 74), collar=(228, 238, 40), cuff=(228, 238, 40),
                 shorts=(18, 36, 74), shorts_stripe=(228, 238, 40), socks=(18, 36, 74), socks_top=(228, 238, 40)),
            dict(shirt=(114, 30, 52), sec=GOLD, acc=GOLD, pattern="solid",
                 collar=GOLD, cuff=GOLD, vneck=True,
                 shorts=(114, 30, 52), shorts_stripe=GOLD, socks=(114, 30, 52), socks_top=GOLD),
        ],
        "liverpool": [
            dict(shirt=(200, 16, 46), sec=(246, 202, 54), acc=WHITE, pattern="pinstripes",
                 collar=WHITE, cuff=WHITE, trim=(246, 202, 54), vneck=True,
                 shorts=(200, 16, 46), shorts_stripe=WHITE, socks=(200, 16, 46), socks_top=WHITE),
            dict(shirt=(34, 52, 48), sec=(54, 168, 148), acc=WHITE, pattern="tonal_diamonds",
                 collar=(54, 168, 148), cuff=WHITE,
                 shorts=(34, 52, 48), shorts_stripe=(54, 168, 148), socks=(34, 52, 48), socks_top=(54, 168, 148)),
            dict(shirt=WHITE, sec=(200, 16, 46), acc=BLACK, pattern="solid",
                 collar=BLACK, cuff=(200, 16, 46), shoulder_stripes=(200, 16, 46),
                 shorts=BLACK, shorts_stripe=(200, 16, 46), socks=WHITE, socks_top=(200, 16, 46)),
        ],
        "chelsea": [
            dict(shirt=(3, 70, 148), sec=WHITE, acc=(235, 92, 46), pattern="tonal_diamonds",
                 collar=(235, 92, 46), cuff=WHITE, trim=(235, 92, 46),
                 shorts=(3, 70, 148), shorts_stripe=WHITE, socks=WHITE, socks_top=(3, 70, 148)),
            dict(shirt=CREAM, sec=(3, 70, 148), acc=(235, 92, 46), pattern="solid",
                 collar=(3, 70, 148), cuff=(235, 92, 46), trim=(3, 70, 148),
                 shorts=(3, 70, 148), shorts_stripe=(235, 92, 46), socks=CREAM, socks_top=(3, 70, 148)),
            dict(shirt=CHARCOAL, sec=(236, 72, 138), acc=(246, 222, 48), pattern="side_panels",
                 collar=(236, 72, 138), cuff=(246, 222, 48),
                 shorts=CHARCOAL, shorts_stripe=(236, 72, 138), socks=CHARCOAL, socks_top=(246, 222, 48)),
        ],
        # Bundesliga
        "bayernmunich": [
            dict(shirt=(220, 5, 45), sec=(148, 10, 32), acc=BLACK, pattern="stripes", stripe_count=7,
                 sleeves=(220, 5, 45), collar=BLACK, cuff=BLACK,
                 shorts=(220, 5, 45), shorts_stripe=BLACK, socks=(220, 5, 45), socks_top=BLACK),
            dict(shirt=BLACK, sec=(38, 198, 198), acc=GOLD, pattern="tonal_diamonds",
                 collar=(38, 198, 198), cuff=GOLD, shoulder_stripes=(38, 198, 198),
                 shorts=BLACK, shorts_stripe=(38, 198, 198), socks=BLACK, socks_top=GOLD),
            dict(shirt=CREAM, sec=(180, 18, 38), acc=(180, 18, 38), pattern="pinstripes",
                 collar=(180, 18, 38), cuff=(180, 18, 38), vneck=True,
                 shorts=(180, 18, 38), shorts_stripe=CREAM, socks=CREAM, socks_top=(180, 18, 38)),
        ],
        "borussiadortmund": [
            dict(shirt=(253, 225, 0), sec=BLACK, acc=BLACK, pattern="pinstripes",
                 collar=BLACK, cuff=BLACK, vneck=True,
                 shorts=BLACK, shorts_stripe=(253, 225, 0), socks=(253, 225, 0), socks_top=BLACK, socks_hoop=BLACK),
            dict(shirt=BLACK, sec=(253, 225, 0), acc=(253, 225, 0), pattern="chest_band",
                 collar=(253, 225, 0), cuff=(253, 225, 0),
                 shorts=BLACK, shorts_stripe=(253, 225, 0), socks=BLACK, socks_top=(253, 225, 0)),
            dict(shirt=WHITE, sec=(253, 225, 0), acc=BLACK, pattern="solid",
                 collar=BLACK, cuff=(253, 225, 0), trim=BLACK,
                 shorts=WHITE, shorts_stripe=BLACK, socks=WHITE, socks_top=BLACK),
        ],
        "bayerleverkusen": [
            dict(shirt=(227, 34, 33), sec=BLACK, acc=BLACK, pattern="tonal_diamonds",
                 sleeves=BLACK, collar=BLACK, cuff=(227, 34, 33),
                 shorts=BLACK, shorts_stripe=(227, 34, 33), socks=BLACK, socks_top=(227, 34, 33)),
            dict(shirt=WHITE, sec=(227, 34, 33), acc=BLACK, pattern="sash",
                 collar=BLACK, cuff=(227, 34, 33),
                 shorts=WHITE, shorts_stripe=(227, 34, 33), socks=WHITE, socks_top=(227, 34, 33)),
            dict(shirt=(195, 200, 208), sec=(227, 34, 33), acc=BLACK, pattern="solid",
                 collar=(227, 34, 33), cuff=BLACK,
                 shorts=CHARCOAL, shorts_stripe=(227, 34, 33), socks=(195, 200, 208), socks_top=(227, 34, 33)),
        ],
        # Eredivisie
        "afcajax": [
            dict(shirt=WHITE, sec=(210, 18, 46), acc=(210, 18, 46), pattern="center_band", band_w=120,
                 collar=(210, 18, 46), cuff=(210, 18, 46),
                 shorts=WHITE, shorts_stripe=(210, 18, 46), socks=WHITE, socks_top=(210, 18, 46), socks_hoop=(210, 18, 46)),
            dict(shirt=(16, 42, 92), sec=(236, 204, 52), acc=(56, 178, 214), pattern="side_panels",
                 collar=(236, 204, 52), cuff=(56, 178, 214), shoulder_stripes=(236, 204, 52),
                 shorts=(16, 42, 92), shorts_stripe=(236, 204, 52), socks=(16, 42, 92), socks_top=(236, 204, 52)),
            dict(shirt=(226, 220, 208), sec=(148, 26, 48), acc=BLACK, pattern="tonal_diamonds",
                 collar=(148, 26, 48), cuff=BLACK,
                 shorts=(148, 26, 48), shorts_stripe=(226, 220, 208), socks=(226, 220, 208), socks_top=(148, 26, 48)),
        ],
        "psv": [
            dict(shirt=(224, 24, 34), sec=WHITE, acc=BLACK, pattern="stripes", stripe_count=7,
                 sleeves=(224, 24, 34), collar=BLACK, cuff=WHITE,
                 shorts=BLACK, shorts_stripe=WHITE, socks=WHITE, socks_top=(224, 24, 34), socks_hoop=(224, 24, 34)),
            dict(shirt=(18, 26, 52), sec=(142, 236, 42), acc=(58, 198, 214), pattern="sash",
                 collar=(142, 236, 42), cuff=(58, 198, 214),
                 shorts=(18, 26, 52), shorts_stripe=(142, 236, 42), socks=(18, 26, 52), socks_top=(142, 236, 42)),
            dict(shirt=BLACK, sec=(224, 24, 34), acc=WHITE, pattern="side_panels",
                 collar=(224, 24, 34), cuff=WHITE,
                 shorts=BLACK, shorts_stripe=(224, 24, 34), socks=BLACK, socks_top=(224, 24, 34)),
        ],
        # La Liga
        "fcbarcelona": [
            dict(shirt=(0, 77, 152), sec=(165, 0, 68), acc=GOLD, pattern="stripes", stripe_count=5,
                 sleeves=(0, 77, 152), collar=(165, 0, 68), cuff=GOLD, trim=GOLD, vneck=True,
                 shorts=(0, 56, 118), shorts_stripe=(165, 0, 68), socks=(0, 77, 152), socks_top=(165, 0, 68), socks_hoop=GOLD),
            dict(shirt=BLACK, sec=(0, 77, 152), acc=(165, 0, 68), pattern="side_panels",
                 collar=(165, 0, 68), cuff=(0, 77, 152),
                 shorts=BLACK, shorts_stripe=(165, 0, 68), socks=BLACK, socks_top=(0, 77, 152)),
            dict(shirt=(168, 232, 46), sec=NAVY, acc=BLACK, pattern="tonal_diamonds",
                 collar=BLACK, cuff=BLACK,
                 shorts=(168, 232, 46), shorts_stripe=BLACK, socks=(168, 232, 46), socks_top=BLACK),
        ],
        "realmadrid": [
            dict(shirt=(248, 249, 252), sec=BLACK, acc=GOLD, pattern="tonal_diamonds",
                 collar=BLACK, cuff=GOLD, trim=GOLD, shoulder_stripes=BLACK, vneck=True,
                 shorts=(248, 249, 252), shorts_stripe=BLACK, socks=(248, 249, 252), socks_top=BLACK),
            dict(shirt=(238, 110, 28), sec=BLACK, acc=WHITE, pattern="solid",
                 collar=BLACK, cuff=BLACK, shoulder_stripes=BLACK,
                 shorts=(238, 110, 28), shorts_stripe=BLACK, socks=(238, 110, 28), socks_top=BLACK),
            dict(shirt=(68, 72, 82), sec=WHITE, acc=WHITE, pattern="solid",
                 collar=WHITE, cuff=WHITE, shoulder_stripes=WHITE,
                 shorts=(68, 72, 82), shorts_stripe=WHITE, socks=(68, 72, 82), socks_top=WHITE),
        ],
        "atleticomadrid": [
            dict(shirt=(203, 53, 36), sec=WHITE, acc=(22, 62, 138), pattern="stripes", stripe_count=7,
                 sleeves=(203, 53, 36), collar=(22, 62, 138), cuff=(22, 62, 138),
                 shorts=(22, 62, 138), shorts_stripe=WHITE, socks=(203, 53, 36), socks_top=(22, 62, 138)),
            dict(shirt=(156, 206, 236), sec=(22, 62, 138), acc=(203, 53, 36), pattern="solid",
                 collar=(22, 62, 138), cuff=(203, 53, 36),
                 shorts=(22, 62, 138), shorts_stripe=(156, 206, 236), socks=(156, 206, 236), socks_top=(22, 62, 138)),
            dict(shirt=(16, 26, 56), sec=(228, 76, 138), acc=(56, 178, 224), pattern="side_panels",
                 collar=(228, 76, 138), cuff=(56, 178, 224),
                 shorts=(16, 26, 56), shorts_stripe=(228, 76, 138), socks=(16, 26, 56), socks_top=(228, 76, 138)),
        ],
        # Serie A
        "intermilan": [
            dict(shirt=(1, 24, 148), sec=BLACK, acc=WHITE, pattern="stripes", stripe_count=7,
                 sleeves=(1, 24, 148), collar=BLACK, cuff=BLACK, trim=GOLD,
                 shorts=BLACK, shorts_stripe=(1, 24, 148), socks=BLACK, socks_top=(1, 24, 148)),
            dict(shirt=WHITE, sec=(14, 34, 78), acc=GOLD, pattern="chest_band", trim=GOLD,
                 collar=(14, 34, 78), cuff=(14, 34, 78),
                 shorts=WHITE, shorts_stripe=(14, 34, 78), socks=WHITE, socks_top=(14, 34, 78)),
            dict(shirt=(242, 198, 42), sec=BLACK, acc=BLACK, pattern="tonal_diamonds",
                 collar=BLACK, cuff=BLACK,
                 shorts=BLACK, shorts_stripe=(242, 198, 42), socks=(242, 198, 42), socks_top=BLACK),
        ],
        "acmilan": [
            dict(shirt=(204, 16, 30), sec=BLACK, acc=WHITE, pattern="stripes", stripe_count=7,
                 sleeves=BLACK, collar=WHITE, cuff=WHITE,
                 shorts=WHITE, shorts_stripe=(204, 16, 30), socks=BLACK, socks_top=(204, 16, 30), socks_hoop=WHITE),
            dict(shirt=WHITE, sec=(204, 16, 30), acc=BLACK, pattern="solid",
                 collar=(204, 16, 30), cuff=BLACK, trim=(204, 16, 30), vneck=True,
                 shorts=WHITE, shorts_stripe=BLACK, socks=WHITE, socks_top=(204, 16, 30)),
            dict(shirt=(112, 118, 126), sec=(74, 212, 178), acc=BLACK, pattern="side_panels",
                 collar=BLACK, cuff=(74, 212, 178),
                 shorts=(112, 118, 126), shorts_stripe=(74, 212, 178), socks=(112, 118, 126), socks_top=(74, 212, 178)),
        ],
        "juventus": [
            dict(shirt=BLACK, sec=WHITE, acc=WHITE, pattern="stripes", stripe_count=7,
                 sleeves=BLACK, collar=BLACK, cuff=WHITE,
                 shorts=BLACK, shorts_stripe=WHITE, socks=BLACK, socks_top=WHITE),
            dict(shirt=(246, 212, 46), sec=(175, 182, 192), acc=NAVY, pattern="hoops",
                 collar=NAVY, cuff=NAVY, shoulder_stripes=NAVY,
                 shorts=NAVY, shorts_stripe=(246, 212, 46), socks=(246, 212, 46), socks_top=NAVY),
            dict(shirt=(14, 24, 54), sec=GOLD, acc=GOLD, pattern="tonal_diamonds",
                 collar=GOLD, cuff=GOLD, shoulder_stripes=GOLD,
                 shorts=(14, 24, 54), shorts_stripe=GOLD, socks=(14, 24, 54), socks_top=GOLD),
        ],
        "napoli": [
            dict(shirt=(18, 160, 215), sec=WHITE, acc=NAVY, pattern="solid",
                 collar=WHITE, cuff=NAVY, trim=WHITE, vneck=True,
                 shorts=WHITE, shorts_stripe=(18, 160, 215), socks=(18, 160, 215), socks_top=WHITE),
            dict(shirt=WHITE, sec=NAVY, acc=(18, 160, 215), pattern="solid",
                 collar=NAVY, cuff=(18, 160, 215), trim=WHITE,
                 shorts=NAVY, shorts_stripe=(18, 160, 215), socks=WHITE, socks_top=NAVY),
            dict(shirt=(14, 24, 58), sec=(18, 160, 215), acc=WHITE, pattern="tonal_diamonds",
                 collar=(18, 160, 215), cuff=(18, 160, 215),
                 shorts=(14, 24, 58), shorts_stripe=(18, 160, 215), socks=(14, 24, 58), socks_top=(18, 160, 215)),
        ],
        # Ligue 1
        "psg": [
            dict(shirt=(0, 65, 112), sec=(218, 41, 28), acc=WHITE, pattern="hechter",
                 collar=(218, 41, 28), cuff=(218, 41, 28), trim=WHITE,
                 shorts=(0, 65, 112), shorts_stripe=(218, 41, 28), socks=(0, 65, 112), socks_top=(218, 41, 28)),
            dict(shirt=WHITE, sec=(218, 41, 28), acc=(0, 65, 112), pattern="sash",
                 collar=(0, 65, 112), cuff=(218, 41, 28),
                 shorts=WHITE, shorts_stripe=(0, 65, 112), socks=WHITE, socks_top=(0, 65, 112)),
            dict(shirt=(238, 168, 188), sec=BLACK, acc=BLACK, pattern="center_band", band_w=64,
                 collar=BLACK, cuff=BLACK,
                 shorts=BLACK, shorts_stripe=(238, 168, 188), socks=(238, 168, 188), socks_top=BLACK),
        ],
    }


def render_logos_preview(ui_logos: Dict[str, Image.Image]):
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    cols = 6
    cell_w, cell_h = 190, 210
    rows = (len(LOGO_SPECS) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (8, 22, 42))
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default()

    for idx, (key, _, _, _, label) in enumerate(LOGO_SPECS):
        r, c = divmod(idx, cols)
        x0, y0 = c * cell_w, r * cell_h
        draw.rectangle([x0 + 4, y0 + 4, x0 + cell_w - 5, y0 + cell_h - 5], outline=(28, 72, 128))
        thumb = ui_logos[key].resize((148, 148), Image.Resampling.LANCZOS)
        sheet.paste(thumb, (x0 + (cell_w - 148) // 2, y0 + 12), thumb)
        draw.text((x0 + 14, y0 + 172), label, fill=(230, 240, 255), font=font)

    out_path = os.path.join(PREVIEW_DIR, "logos_preview.png")
    sheet.save(out_path, "PNG")
    print("Saved preview:", out_path)


def render_kits_preview(kit_paths: List[Tuple[str, str]]):
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    cols = 6
    cell_w, cell_h = 220, 245
    rows = (len(kit_paths) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell_w, rows * cell_h), (18, 24, 34))
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default()

    for idx, (label, path) in enumerate(kit_paths):
        r, c = divmod(idx, cols)
        x0, y0 = c * cell_w, r * cell_h
        with Image.open(path) as im:
            thumb = im.resize((200, 200), Image.Resampling.LANCZOS)
        sheet.paste(thumb, (x0 + 10, y0 + 8))
        draw.text((x0 + 12, y0 + 216), label, fill=(235, 240, 250), font=font)

    out_path = os.path.join(PREVIEW_DIR, "kits_preview.png")
    sheet.save(out_path, "PNG")
    print("Saved preview:", out_path)


def main():
    raw_logos = download_all_raw_logos()
    ui_logos: Dict[str, Image.Image] = {}
    kit_crests: Dict[str, Image.Image] = {}

    for key, _, _, rel_path, _ in LOGO_SPECS:
        ui_img, crest_raw = make_ui_logo(raw_logos[key], key)
        out_path = os.path.join(DB_DIR, rel_path)
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        ui_img.save(out_path, "PNG")
        ui_logos[key] = ui_img
        kit_crests[key] = crest_raw

    print(f"Saved {len(LOGO_SPECS)} UI logos (256x256 RGBA).")

    update_database()
    print("Updated database.sqlite (Trendyol Süper Lig + club colors).")

    # Map team keys to kit_url bases from DB
    conn = sqlite3.connect(DB_PATH)
    rows = conn.execute("SELECT name, logo_url, kit_url FROM teams ORDER BY league_id, id").fetchall()
    conn.close()

    logo_rel_to_key = {rel: key for key, _, _, rel, _ in LOGO_SPECS}
    specs = get_team_kit_specs()
    preview_items: List[Tuple[str, str]] = []

    kits_written = 0
    for name, logo_rel, kit_rel in rows:
        key = logo_rel_to_key[logo_rel]
        team_specs = specs[key]
        crest = kit_crests[key]
        for idx, kspec in enumerate(team_specs, start=1):
            kit_path = os.path.join(DB_DIR, f"{kit_rel}_kit_0{idx}.png")
            kit_img = create_kit_image(kspec, crest, key)
            kit_img.save(kit_path, "PNG")
            kits_written += 1
            if idx == 1 or key in {"fenerbahce", "galatasaray", "besiktas", "trabzonspor"}:
                preview_items.append((f"{key} #{idx}", kit_path))

    print(f"Generated {kits_written} authentic kits (1024x1024 RGB).")
    render_logos_preview(ui_logos)
    render_kits_preview(preview_items)


if __name__ == "__main__":
    main()
