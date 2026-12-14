#!/usr/bin/env python3
"""Generate 1024x1024 Home/Away kits, 256x256 club crests, and league logos."""

from __future__ import annotations

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont


def make_kit(
    out_path: Path,
    primary: tuple[int, int, int],
    secondary: tuple[int, int, int],
    accent: tuple[int, int, int],
    shorts_color: tuple[int, int, int],
    socks_color: tuple[int, int, int],
    pattern: str = "solid",
) -> None:
    """Create a 1024x1024 kit texture aligned to fullbody.ase UVs."""
    w, h = 1024, 1024
    img = Image.new("RGB", (w, h), (0, 0, 0))
    draw = ImageDraw.Draw(img)

    # Shirt + sleeves + torso fill (V in [0.436, 0.993] -> y in [7, 578])
    shirt_y0, shirt_y1 = 0, 422
    shorts_y0, shorts_y1 = 422, 585

    # Paint shirt halves (front x=0..508, back x=516..1024)
    for half_x in (0, 516):
        hw = 508
        draw.rectangle([half_x, shirt_y0, half_x + hw, shirt_y1], fill=primary)
        if pattern == "halves":
            draw.rectangle([half_x + hw // 2, shirt_y0, half_x + hw, shirt_y1], fill=secondary)
        elif pattern == "vstripes":
            stripe_w = 48
            for sx in range(half_x + 110, half_x + hw - 110, stripe_w * 2):
                draw.rectangle([sx, shirt_y0, sx + stripe_w, shirt_y1], fill=secondary)
        elif pattern == "centerstripe":
            cx = half_x + hw // 2
            draw.rectangle([cx - 46, shirt_y0, cx + 46, shirt_y1], fill=secondary)
            draw.rectangle([cx - 52, shirt_y0, cx - 46, shirt_y1], fill=accent)
            draw.rectangle([cx + 46, shirt_y0, cx + 52, shirt_y1], fill=accent)
        elif pattern == "sash":
            draw.polygon(
                [
                    (half_x + 120, shirt_y0),
                    (half_x + 205, shirt_y0),
                    (half_x + hw - 110, shirt_y1),
                    (half_x + hw - 195, shirt_y1),
                ],
                fill=secondary,
            )
        elif pattern == "hoops":
            for sy in range(shirt_y0 + 30, shirt_y1, 76):
                draw.rectangle([half_x, sy, half_x + hw, sy + 36], fill=secondary)

        # Collar & sleeve cuff trim
        cx = half_x + hw // 2
        if half_x == 0:
            draw.chord([cx - 64, -46, cx + 64, 52], start=0, end=180, fill=accent)
            draw.chord([cx - 50, -46, cx + 50, 38], start=0, end=180, fill=(24, 24, 28))
        else:
            draw.rectangle([cx - 58, 0, cx + 58, 20], fill=accent)
        # Side seam accents + sleeve cuffs
        draw.rectangle([half_x, shirt_y0, half_x + 14, 170], fill=accent)
        draw.rectangle([half_x + hw - 14, shirt_y0, half_x + hw, 170], fill=accent)

        # Shorts (front x=100..410, back x=614..924)
        draw.rectangle([half_x, shorts_y0, half_x + hw, shorts_y1], fill=shorts_color)
        draw.rectangle([half_x, shorts_y1 - 10, half_x + hw, shorts_y1], fill=accent)

    # Socks (y=585..775, left & right blocks)
    draw.rectangle([4, 586, 276, 774], fill=socks_color)
    draw.rectangle([282, 586, 554, 774], fill=socks_color)
    draw.rectangle([4, 586, 276, 616], fill=accent)
    draw.rectangle([282, 586, 554, 616], fill=accent)

    # Subtle fabric shadow gradient across shirt/shorts for 3D depth
    shade = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sdraw = ImageDraw.Draw(shade)
    for y in range(shirt_y0, shirt_y1):
        alpha = int(32 * (y / float(shirt_y1)))
        sdraw.line([(0, y), (w, y)], fill=(0, 0, 0, alpha))
    img = Image.alpha_composite(img.convert("RGBA"), shade).convert("RGB")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG", optimize=True)


def make_crest(
    out_path: Path,
    font_path: Path,
    abbr: str,
    primary: tuple[int, int, int],
    secondary: tuple[int, int, int],
    trim: tuple[int, int, int],
    pattern: str = "vstripes",
    text_color: tuple[int, int, int] = (255, 255, 255),
) -> None:
    """Create a 256x256 transparent PNG club crest."""
    w, h = 256, 256
    shield_mask = Image.new("L", (w, h), 0)
    mdraw = ImageDraw.Draw(shield_mask)
    shield_poly = [(36, 26), (220, 26), (220, 146), (128, 232), (36, 146)]
    mdraw.polygon(shield_poly, fill=255)

    body = Image.new("RGBA", (w, h), (*primary, 255))
    bdraw = ImageDraw.Draw(body)
    if pattern == "halves":
        bdraw.rectangle([128, 0, 256, 256], fill=(*secondary, 255))
    elif pattern == "vstripes":
        for x in range(44, 212, 42):
            bdraw.rectangle([x, 0, x + 21, 256], fill=(*secondary, 255))
    elif pattern == "centerstripe":
        bdraw.rectangle([98, 0, 158, 256], fill=(*secondary, 255))
    elif pattern == "sash":
        bdraw.polygon([(30, 20), (88, 20), (226, 200), (168, 200)], fill=(*secondary, 255))
    elif pattern == "hoops":
        for y in range(40, 220, 44):
            bdraw.rectangle([0, y, 256, y + 22], fill=(*secondary, 255))

    crest = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    crest.paste(body, (0, 0), shield_mask)

    cdraw = ImageDraw.Draw(crest)
    cdraw.polygon(shield_poly, outline=(*trim, 255), width=8)
    # Center banner for club abbreviation
    cdraw.rounded_rectangle([42, 92, 214, 158], radius=10, fill=(10, 18, 34, 228), outline=(*trim, 255), width=3)

    font = ImageFont.truetype(str(font_path), 46 if len(abbr) <= 3 else 38)
    bbox = cdraw.textbbox((0, 0), abbr, font=font)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    cdraw.text((128 - tw / 2 - bbox[0], 125 - th / 2 - bbox[1]), abbr, font=font, fill=(*text_color, 255))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    crest.save(out_path, "PNG")


def make_league_logo(
    out_path: Path,
    font_path: Path,
    title: str,
    sub: str,
    primary: tuple[int, int, int],
    accent: tuple[int, int, int],
) -> None:
    w, h = 256, 256
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    draw.ellipse([18, 18, 238, 238], fill=(*primary, 248), outline=(*accent, 255), width=9)
    draw.ellipse([32, 32, 224, 224], outline=(255, 255, 255, 190), width=3)

    f_title = ImageFont.truetype(str(font_path), 40 if len(title) <= 8 else 32)
    f_sub = ImageFont.truetype(str(font_path), 24)

    tb = draw.textbbox((0, 0), title, font=f_title)
    draw.text((128 - (tb[2] - tb[0]) / 2 - tb[0], 110 - (tb[3] - tb[1]) / 2 - tb[1]), title, font=f_title, fill=(255, 255, 255, 255))

    sb = draw.textbbox((0, 0), sub, font=f_sub)
    draw.text((128 - (sb[2] - sb[0]) / 2 - sb[0], 158 - (sb[3] - sb[1]) / 2 - sb[1]), sub, font=f_sub, fill=(*accent, 255))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")


def generate_all(repo_root: Path) -> None:
    db_root = repo_root / "data" / "databases" / "default"
    font_path = repo_root / "data" / "media" / "fonts" / "alegreya" / "AlegreyaSansSC-Black.ttf"

    # 3 new league logos
    leagues = [
        ("images_competitions/superlig.png", "SÜPER LİG", "TÜRKİYE", (168, 16, 28), (255, 200, 45)),
        ("images_competitions/seriea.png", "SERIE A", "ITALIA", (14, 54, 128), (0, 200, 255)),
        ("images_competitions/ligue1.png", "LIGUE 1", "FRANCE", (16, 32, 68), (210, 255, 0)),
    ]
    for rel, title, sub, prim, acc in leagues:
        make_league_logo(db_root / rel, font_path, title, sub, prim, acc)

    # 14 new clubs: (rel_prefix, abbr, pattern, home_args, away_args, crest_colors)
    clubs = [
        (
            "images_teams/premierleague/mancity",
            "MCI",
            "solid",
            ((108, 171, 221), (255, 255, 255), (255, 255, 255), (250, 250, 255), (108, 171, 221)),
            ((24, 30, 46), (108, 171, 221), (255, 205, 65), (24, 30, 46), (24, 30, 46)),
            ((108, 171, 221), (28, 44, 91), (255, 205, 65), "solid"),
        ),
        (
            "images_teams/premierleague/liverpool",
            "LIV",
            "solid",
            ((200, 16, 46), (255, 255, 255), (255, 255, 255), (200, 16, 46), (200, 16, 46)),
            ((244, 244, 240), (200, 16, 46), (28, 32, 36), (24, 26, 30), (244, 244, 240)),
            ((200, 16, 46), (0, 163, 152), (255, 205, 65), "solid"),
        ),
        (
            "images_teams/premierleague/chelsea",
            "CHE",
            "solid",
            ((3, 70, 148), (255, 255, 255), (255, 255, 255), (3, 70, 148), (250, 250, 255)),
            ((245, 245, 250), (3, 70, 148), (235, 110, 40), (245, 245, 250), (3, 70, 148)),
            ((3, 70, 148), (255, 255, 255), (219, 161, 17), "solid"),
        ),
        (
            "images_teams/1bundesliga/bayerleverkusen",
            "B04",
            "sash",
            ((22, 22, 26), (227, 34, 33), (255, 255, 255), (22, 22, 26), (22, 22, 26)),
            ((245, 245, 245), (227, 34, 33), (22, 22, 26), (245, 245, 245), (245, 245, 245)),
            ((22, 22, 26), (227, 34, 33), (255, 255, 255), "sash"),
        ),
        (
            "images_teams/primeradivision/atleticomadrid",
            "ATM",
            "vstripes",
            ((203, 53, 36), (250, 250, 250), (39, 46, 97), (39, 46, 97), (203, 53, 36)),
            ((30, 40, 82), (203, 53, 36), (250, 250, 250), (30, 40, 82), (30, 40, 82)),
            ((203, 53, 36), (250, 250, 250), (39, 46, 97), "vstripes"),
        ),
        (
            "images_teams/superlig/galatasaray",
            "GS",
            "halves",
            ((169, 4, 50), (253, 185, 18), (253, 185, 18), (250, 250, 250), (169, 4, 50)),
            ((248, 248, 250), (169, 4, 50), (253, 185, 18), (24, 24, 28), (248, 248, 250)),
            ((169, 4, 50), (253, 185, 18), (253, 185, 18), "halves"),
        ),
        (
            "images_teams/superlig/fenerbahce",
            "FB",
            "vstripes",
            ((0, 45, 114), (255, 237, 0), (255, 255, 255), (0, 45, 114), (0, 45, 114)),
            ((248, 248, 252), (0, 45, 114), (255, 237, 0), (0, 45, 114), (248, 248, 252)),
            ((0, 45, 114), (255, 237, 0), (255, 237, 0), "vstripes"),
        ),
        (
            "images_teams/superlig/besiktas",
            "BJK",
            "solid",
            ((248, 248, 250), (20, 20, 24), (20, 20, 24), (20, 20, 24), (248, 248, 250)),
            ((20, 20, 24), (248, 248, 250), (210, 30, 40), (20, 20, 24), (20, 20, 24)),
            ((20, 20, 24), (248, 248, 250), (210, 30, 40), "vstripes"),
        ),
        (
            "images_teams/superlig/trabzonspor",
            "TS",
            "vstripes",
            ((122, 17, 45), (59, 171, 224), (255, 255, 255), (122, 17, 45), (122, 17, 45)),
            ((244, 246, 250), (122, 17, 45), (59, 171, 224), (59, 171, 224), (244, 246, 250)),
            ((122, 17, 45), (59, 171, 224), (255, 210, 70), "vstripes"),
        ),
        (
            "images_teams/seriea/intermilan",
            "INT",
            "vstripes",
            ((1, 14, 128), (18, 18, 22), (255, 210, 60), (18, 18, 22), (18, 18, 22)),
            ((246, 248, 252), (1, 14, 128), (255, 210, 60), (246, 248, 252), (246, 248, 252)),
            ((1, 14, 128), (18, 18, 22), (212, 175, 55), "vstripes"),
        ),
        (
            "images_teams/seriea/acmilan",
            "ACM",
            "vstripes",
            ((204, 16, 30), (18, 18, 20), (255, 255, 255), (18, 18, 20), (18, 18, 20)),
            ((248, 248, 250), (204, 16, 30), (18, 18, 20), (248, 248, 250), (248, 248, 250)),
            ((204, 16, 30), (18, 18, 20), (235, 235, 240), "vstripes"),
        ),
        (
            "images_teams/seriea/juventus",
            "JUV",
            "vstripes",
            ((248, 248, 250), (20, 20, 24), (245, 196, 40), (20, 20, 24), (20, 20, 24)),
            ((24, 34, 62), (245, 196, 40), (255, 255, 255), (24, 34, 62), (24, 34, 62)),
            ((20, 20, 24), (248, 248, 250), (212, 175, 55), "vstripes"),
        ),
        (
            "images_teams/seriea/napoli",
            "NAP",
            "solid",
            ((18, 160, 215), (255, 255, 255), (255, 255, 255), (248, 250, 255), (18, 160, 215)),
            ((22, 30, 48), (18, 160, 215), (255, 255, 255), (22, 30, 48), (22, 30, 48)),
            ((18, 160, 215), (10, 45, 110), (255, 255, 255), "solid"),
        ),
        (
            "images_teams/ligue1/psg",
            "PSG",
            "centerstripe",
            ((0, 65, 112), (218, 41, 28), (255, 255, 255), (0, 65, 112), (0, 65, 112)),
            ((246, 248, 252), (0, 65, 112), (218, 41, 28), (246, 248, 252), (246, 248, 252)),
            ((0, 65, 112), (218, 41, 28), (255, 255, 255), "centerstripe"),
        ),
    ]

    for rel_prefix, abbr, pat, home, away, crest in clubs:
        make_kit(db_root / f"{rel_prefix}_kit_01.png", *home, pattern=pat)
        make_kit(db_root / f"{rel_prefix}_kit_02.png", *away, pattern="solid" if pat == "solid" else "centerstripe")
        make_crest(db_root / f"{rel_prefix}_logo.png", font_path, abbr, crest[0], crest[1], crest[2], pattern=crest[3])

    print(f"Generated {len(leagues)} league logos and {len(clubs)} clubs' crests + home/away kits.")


if __name__ == "__main__":
    generate_all(Path(__file__).resolve().parent.parent)
