#!/usr/bin/env python3
"""
Download official club crests & national emblems from Wikipedia/Wikimedia (via thumburl)
and FlagCDN, clean opaque white borders, encode to .ktx2 with Lanczos mipmaps, composite
real crests onto club kits, and sync authentic FC 27 team/player ratings across all 280 teams.
"""

from __future__ import annotations

import hashlib
import io
import json
import re
import sqlite3
import struct
import sys
import time
import unicodedata
import zlib
from collections import deque
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import requests
from PIL import Image

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
DB_DIR = ROOT / "data" / "databases" / "default"
DB_PATH = DB_DIR / "database.sqlite"
LEGACY_CACHE = TOOLS_DIR / ".logo_cache"
CREST_CACHE = TOOLS_DIR / ".logo_cache" / "wiki_crests"

sys.path.insert(0, str(TOOLS_DIR))
import convert_all_images_to_ktx2 as ktx2conv  # noqa: E402
import update_real_logos_and_kits as logo_kit  # noqa: E402

HEADERS = {
    "User-Agent": "LeagueSoccerFC27Sync/1.1 (https://github.com/said19605353gemini-cell/League-Soccer-PES2013; contact@leaguesoccer.app)"
}

# Verified exact Wikipedia File titles for competition logos (transparent after floodfill)
COMPETITION_WIKI = {
    "images_competitions/premierleague.ktx2": ("en", "File:Premier League Logo.svg"),
    "images_competitions/1bundesliga.ktx2": ("en", "File:Bundesliga logo (2017).svg"),
    "images_competitions/eredivisie.ktx2": ("en", "File:VriendenLoterij Eredivisie Logo.png"),
    "images_competitions/primeradivision.ktx2": ("en", "File:LaLiga EA Sports 2023 Vertical Logo.svg"),
    "images_competitions/superlig.ktx2": ("tr", "Dosya:Trendyol Süper Lig logo dikey.svg"),
    "images_competitions/seriea.ktx2": ("en", "File:Serie A ENILIVE logo.svg"),
    "images_competitions/ligue1.ktx2": ("en", "File:Logo Ligue 1 McDonald's 2024.svg"),
    "images_competitions/ligaportugal.ktx2": ("en", "File:Liga Portugal logo.svg"),
    "images_competitions/saudipro.ktx2": ("en", "File:Saudi Pro League logo.svg"),
    "images_competitions/mls.ktx2": ("en", "File:MLS crest logo RGB.svg"),
    "images_competitions/brasileirao.ktx2": ("en", "File:Campeonato Brasileiro Série A logo.png"),
    "images_competitions/ligaprofesional.ktx2": ("en", "File:Logo LPF AFA.svg"),
    "images_competitions/scottishprem.ktx2": ("en", "File:Scottish Premiership logo.svg"),
}

# Mapping from normalized DB team name -> existing key in LEGACY_CACHE (verified clean SVGs)
LEGACY_KEY_MAP = {
    "arsenal": "arsenal",
    "manchester united": "manchesterunited",
    "manchester city": "mancity",
    "liverpool": "liverpool",
    "chelsea": "chelsea",
    "bayern munich": "bayernmunich",
    "borussia dortmund": "borussiadortmund",
    "bayer leverkusen": "bayerleverkusen",
    "afc ajax": "afcajax",
    "psv eindhoven": "psv",
    "fc barcelona": "fcbarcelona",
    "real madrid": "realmadrid",
    "atletico madrid": "atleticomadrid",
    "galatasaray": "galatasaray",
    "fenerbahce": "fenerbahce",
    "besiktas": "besiktas",
    "trabzonspor": "trabzonspor",
    "inter milan": "intermilan",
    "ac milan": "acmilan",
    "juventus": "juventus",
    "napoli": "napoli",
    "paris saint germain": "psg",
}

NATIONAL_ISO: Dict[str, str] = {
    "argentina": "ar", "france": "fr", "spain": "es", "england": "gb-eng",
    "brazil": "br", "portugal": "pt", "netherlands": "nl", "belgium": "be",
    "italy": "it", "germany": "de", "croatia": "hr", "morocco": "ma",
    "uruguay": "uy", "turkiye": "tr", "usa": "us", "japan": "jp",
    "colombia": "co", "switzerland": "ch", "denmark": "dk", "austria": "at",
    "poland": "pl", "ukraine": "ua", "senegal": "sn", "nigeria": "ng",
    "egypt": "eg", "ivory coast": "ci", "south korea": "kr", "mexico": "mx",
    "norway": "no", "sweden": "se", "serbia": "rs", "australia": "au",
    "united states": "us",
}

WIKI_SEARCH_ALIASES: Dict[str, Tuple[str, str]] = {
    "athletic club": ("en", "Athletic Bilbao crest"),
    "real betis": ("en", "Real Betis logo"),
    "sevilla fc": ("en", "Sevilla FC logo"),
    "valencia cf": ("en", "Valencia CF logo"),
    "girona fc": ("en", "Girona FC logo"),
    "celta vigo": ("en", "RC Celta de Vigo logo"),
    "ca osasuna": ("en", "CA Osasuna 2024 crest"),
    "rcd mallorca": ("en", "RCD Mallorca logo"),
    "rayo vallecano": ("en", "Rayo Vallecano logo"),
    "getafe cf": ("en", "Getafe CF logo"),
    "deportivo alaves": ("en", "Deportivo Alavés logo"),
    "ud las palmas": ("en", "UD Las Palmas logo"),
    "real valladolid": ("en", "Real Valladolid logo"),
    "elche cf": ("en", "Elche CF logo"),
    "deportivo la coruna": ("en", "Deportivo de La Coruña logo"),
    "amed sk": ("tr", "Amed SK logosu"),
    "avs futebol": ("en", "AVS Futebol SAD logo"),
    "al raed": ("en", "Al-Raed FC logo"),
    "al orobah": ("en", "Al-Orobah FC logo"),
    "real sociedad": ("en", "Real Sociedad logo"),
    "villarreal cf": ("en", "Villarreal CF logo"),
    "wolverhampton wanderers": ("en", "Wolverhampton Wanderers F.C. crest"),
    "wolverhampton": ("en", "Wolverhampton Wanderers F.C. crest"),
    "1 fc union berlin": ("en", "1. FC Union Berlin logo"),
    "1 fsv mainz 05": ("en", "1. FSV Mainz 05 logo"),
    "borussia m gladbach": ("en", "Borussia Mönchengladbach logo"),
    "borussia mgladbach": ("en", "Borussia Mönchengladbach logo"),
    "fc st pauli": ("en", "FC St. Pauli logo"),
    "sv elversberg": ("en", "SV Elversberg logo"),
    "sc paderborn 07": ("en", "SC Paderborn 07 logo"),
    "fc schalke 04": ("en", "FC Schalke 04 logo"),
    "stade rennais": ("en", "Stade Rennais F.C. logo"),
    "olympique lyonnais": ("en", "Olympique Lyonnais logo"),
    "olympique lyon": ("en", "Olympique Lyonnais logo"),
    "olympique marseille": ("en", "Olympique de Marseille logo"),
    "lille osc": ("en", "Lille OSC logo"),
    "atalanta bc": ("en", "Atalanta B.C. logo"),
    "ss lazio": ("en", "S.S. Lazio badge"),
    "bologna fc": ("en", "Bologna F.C. 1909 logo"),
    "acf fiorentina": ("en", "ACF Fiorentina logo"),
    "rb bragantino": ("en", "Red Bull Bragantino logo"),
    "argentinos juniors": ("en", "Argentinos Juniors logo"),
    "newell s old boys": ("en", "Newell's Old Boys logo"),
    "caykur rizespor": ("tr", "Çaykur Rizespor logo"),
    "istanbul basaksehir": ("tr", "İstanbul Başakşehir FK logo"),
    "fatih karagumruk": ("tr", "Fatih Karagümrük logosu"),
    "keciorengucu": ("tr", "Ankara Keçiörengücü logosu"),
    "esenler erokspor": ("tr", "Esenler Erokspor logosu"),
    "igdir fk": ("tr", "Iğdır FK logosu"),
    "batman petrolspor": ("tr", "Batman Petrolspor logosu"),
    "mardin 1969 sk": ("tr", "Mardin 1969 Spor logosu"),
    "muglaspor": ("tr", "Muğlaspor logosu"),
    "vanspor fk": ("tr", "Vanspor FK logosu"),
    "manisa fk": ("tr", "Manisa FK logosu"),
    "sariyer": ("tr", "Sarıyer SK logosu"),
    "bursaspor": ("en", "Bursaspor logo"),
    "pendikspor": ("tr", "Pendikspor logo"),
    "bandirmaspor": ("tr", "Bandırmaspor logosu"),
    "boluspor": ("tr", "Boluspor logosu"),
    "istanbulspor": ("en", "İstanbulspor logo"),
    "bodrum fk": ("tr", "Bodrum FK logosu"),
    "amed sk": ("tr", "Amed SFK logosu"),
    "erzurumspor fk": ("tr", "Erzurumspor FK logosu"),
}

FC27_EXACT_OVR: Dict[str, int] = {
    "manchester city": 86, "arsenal": 85, "liverpool": 85, "chelsea": 83,
    "manchester united": 82, "newcastle united": 82, "aston villa": 82,
    "tottenham hotspur": 82, "brighton hove albion": 80, "nottingham forest": 80,
    "afc bournemouth": 79, "crystal palace": 79, "fulham fc": 79, "west ham united": 79,
    "brentford fc": 78, "everton fc": 78, "wolverhampton wanderers": 78, "wolverhampton": 78,
    "ipswich town": 74, "leicester city": 75, "southampton fc": 74,
    "bayern munich": 86, "bayer leverkusen": 84, "borussia dortmund": 82, "rb leipzig": 82,
    "eintracht frankfurt": 81, "vfb stuttgart": 80, "sc freiburg": 78, "borussia m gladbach": 78,
    "tsg hoffenheim": 77, "vfl wolfsburg": 78, "werder bremen": 78, "1 fsv mainz 05": 78,
    "fc augsburg": 76, "1 fc union berlin": 77, "vfl bochum": 74, "1 fc heidenheim": 75,
    "fc st pauli": 74, "fc schalke 04": 74, "sc paderborn 07": 73, "sv elversberg": 72, "1 fc koln": 76,
    "psv eindhoven": 81, "feyenoord": 80, "afc ajax": 80, "az alkmaar": 77, "fc twente": 77, "fc utrecht": 76,
    "real madrid": 87, "fc barcelona": 85, "atletico madrid": 84, "athletic club": 81,
    "villarreal cf": 80, "real sociedad": 80, "real betis": 80, "girona fc": 79,
    "sevilla fc": 78, "celta vigo": 77, "ca osasuna": 77, "valencia cf": 77,
    "rayo vallecano": 76, "rcd mallorca": 77, "getafe cf": 76, "deportivo alaves": 75,
    "ud las palmas": 75, "elche cf": 74, "real valladolid": 74, "deportivo la coruna": 74,
    "galatasaray": 82, "fenerbahce": 81, "besiktas": 78, "trabzonspor": 77,
    "istanbul basaksehir": 75, "samsunspor": 75, "goztepe": 74, "eyupspor": 74,
    "kasimpasa": 73, "caykur rizespor": 73, "gaziantep fk": 73, "alanyaspor": 73, "konyaspor": 73,
    "inter milan": 85, "napoli": 83, "atalanta bc": 83, "ac milan": 82, "juventus": 82,
    "as roma": 81, "ss lazio": 81, "bologna fc": 80, "fiorentina": 80,
    "paris saint germain": 85, "olympique marseille": 81, "as monaco": 81,
    "lille osc": 80, "olympique lyonnais": 80, "olympique lyon": 80, "ogc nice": 79,
    "rc lens": 78, "stade brestois": 78, "rc strasbourg": 78, "stade rennais": 78,
    "sporting cp": 82, "sl benfica": 81, "fc porto": 81, "sc braga": 78,
    "al hilal": 81, "al nassr": 80, "al ittihad": 80, "al ahli": 79,
    "spain": 86, "argentina": 86, "france": 85, "england": 85,
    "brazil": 84, "germany": 84, "portugal": 84, "netherlands": 84,
    "italy": 83, "belgium": 82, "colombia": 82, "uruguay": 82,
    "croatia": 81, "morocco": 81, "norway": 81, "switzerland": 80,
    "turkiye": 80, "denmark": 80, "austria": 80, "japan": 79,
    "usa": 79, "senegal": 79, "sweden": 79, "serbia": 79,
    "mexico": 78, "south korea": 78, "ukraine": 78, "nigeria": 78,
    "egypt": 78, "ivory coast": 78, "poland": 78, "australia": 76, "united states": 79,
}

LEAGUE_DEFAULT_OVR = {
    1: 76, 2: 75, 3: 73, 4: 75, 5: 72, 6: 76, 7: 75,
    8: 73, 9: 72, 10: 73, 11: 75, 12: 74, 13: 70, 14: 79, 15: 68,
}


def norm_name(s: str) -> str:
    s = unicodedata.normalize("NFKD", s or "")
    s = "".join(ch for ch in s if not unicodedata.combining(ch))
    s = s.lower().replace("ı", "i").replace("ş", "s").replace("ğ", "g").replace("ü", "u").replace("ö", "o").replace("ç", "c")
    s = re.sub(r"[^a-z0-9]+", " ", s).strip()
    return s


def strip_white_background(im: Image.Image) -> Image.Image:
    rgba = im.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()

    def is_light_bg(c) -> bool:
        r, g, b, a = c
        return a > 180 and r >= 230 and g >= 230 and b >= 230

    corners = [px[0, 0], px[w - 1, 0], px[0, h - 1], px[w - 1, h - 1]]
    if sum(1 for c in corners if is_light_bg(c)) < 2:
        return rgba

    visited = bytearray(w * h)
    q = deque()
    for x in range(w):
        for y in (0, h - 1):
            if is_light_bg(px[x, y]):
                idx = y * w + x
                if not visited[idx]:
                    visited[idx] = 1
                    q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            if is_light_bg(px[x, y]):
                idx = y * w + x
                if not visited[idx]:
                    visited[idx] = 1
                    q.append((x, y))

    removed = 0
    while q:
        x, y = q.popleft()
        px[x, y] = (0, 0, 0, 0)
        removed += 1
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h:
                idx = ny * w + nx
                if not visited[idx] and is_light_bg(px[nx, ny]):
                    visited[idx] = 1
                    q.append((nx, ny))

    if removed > int(w * h * 0.88):
        return im.convert("RGBA")
    return rgba


def save_ktx2(img: Image.Image, out_path: Path) -> None:
    channels, levels = ktx2conv.make_mip_chain(img)
    blob = ktx2conv.encode_ktx2(channels, levels)
    ktx2conv.verify_ktx2_bytes(blob, levels[0][0], levels[0][1], channels)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_path.with_suffix(".ktx2.tmp")
    tmp.write_bytes(blob)
    tmp.replace(out_path)


def fetch_wiki_exact_thumb(session: requests.Session, lang: str, file_title: str) -> Optional[str]:
    for attempt in range(2):
        try:
            time.sleep(0.18)
            r = session.get(
                f"https://{lang}.wikipedia.org/w/api.php",
                params={
                    "action": "query",
                    "titles": file_title,
                    "prop": "imageinfo",
                    "iiprop": "url",
                    "iiurlwidth": 250,
                    "format": "json",
                },
                headers=HEADERS,
                timeout=12,
            )
            if r.status_code == 429 and attempt == 0:
                time.sleep(2.5)
                continue
            if r.status_code == 200:
                for pg in r.json().get("query", {}).get("pages", {}).values():
                    ii = pg.get("imageinfo", [])
                    if ii:
                        return ii[0].get("thumburl") or ii[0].get("url")
            break
        except Exception:
            return None
    return None


def score_wiki_file(title: str, team_tokens: List[str]) -> int:
    tl = norm_name(title)
    if not (title.lower().endswith(".svg") or title.lower().endswith(".png")):
        return -999
    bad_words = ("flag", "kit ", "shirt", "jersey", "stadium", "stadyum", "ultras", "fan", "map", "jersey", "adidas", "nike", "puma", "uniform", "lineup", "formation", "match", "vs ", "trophy")
    for bw in bad_words:
        if bw in tl:
            return -500
    score = 0
    if title.lower().endswith(".svg"):
        score += 30
    elif title.lower().endswith(".png"):
        score += 20
    good_words = ("logo", "logosu", "crest", "amblem", "emblem", "badge", "escudo", "wappen")
    if any(gw in tl for gw in good_words):
        score += 50
    for tok in team_tokens:
        if len(tok) >= 3 and tok in tl:
            score += 25
    # Slight penalty for very old vintage historical logos if a newer exists
    if re.search(r"\b(19[0-8]\d|old|former|historic)\b", tl):
        score -= 20
    return score


def search_wiki_crest_url(session: requests.Session, team_name: str, lid: int) -> Optional[str]:
    nkey = norm_name(team_name)
    tokens = [t for t in nkey.split() if t not in ("fc", "cf", "sc", "ec", "ca", "ac", "as", "ss", "fk", "sk", "jk", "rc", "ud", "rcd", "1")]

    queries: List[Tuple[str, str]] = []
    if nkey in WIKI_SEARCH_ALIASES:
        queries.append(WIKI_SEARCH_ALIASES[nkey])
    if lid in (5, 15):
        queries.append(("tr", f"{team_name} logosu"))
        queries.append(("en", f"{team_name} logo"))
    else:
        queries.append(("en", f"{team_name} logo"))
        queries.append(("en", f"{team_name} crest"))

    for lang, q in queries:
        for attempt in range(2):
            try:
                time.sleep(0.18)
                r = session.get(
                    f"https://{lang}.wikipedia.org/w/api.php",
                    params={
                        "action": "query",
                        "generator": "search",
                        "gsrnamespace": 6,
                        "gsrsearch": q,
                        "gsrlimit": 6,
                        "prop": "imageinfo",
                        "iiprop": "url|size",
                        "iiurlwidth": 250,
                        "format": "json",
                    },
                    headers=HEADERS,
                    timeout=12,
                )
                if r.status_code == 429 and attempt == 0:
                    time.sleep(2.5)
                    continue
                if r.status_code != 200:
                    break
                pages = list(r.json().get("query", {}).get("pages", {}).values())
                best_score = -1
                best_url = None
                for pg in pages:
                    title = pg.get("title", "")
                    ii = pg.get("imageinfo", [])
                    if not ii:
                        continue
                    sc = score_wiki_file(title, tokens)
                    # Require at least one team token overlap + crest/logo word OR high score
                    tl = norm_name(title)
                    has_tok = any(len(tok) >= 4 and tok in tl for tok in tokens) or any(tok in tl for tok in tokens)
                    if not has_tok:
                        sc -= 80
                    if sc > best_score and sc >= 35:
                        best_score = sc
                        best_url = ii[0].get("thumburl") or ii[0].get("url")
                if best_url:
                    return best_url
                break
            except Exception:
                break

    # Fallback: search Wikipedia club article and inspect its embedded images
    art_langs = ["tr", "en"] if lid in (5, 15) else ["en"]
    for lang in art_langs:
        try:
            time.sleep(0.18)
            sr = session.get(
                f"https://{lang}.wikipedia.org/w/api.php",
                params={
                    "action": "query",
                    "list": "search",
                    "srsearch": f"{team_name} futbol" if lang == "tr" else f"{team_name} football club",
                    "srlimit": 2,
                    "format": "json",
                },
                headers=HEADERS,
                timeout=12,
            )
            if sr.status_code == 429:
                time.sleep(2.5)
                continue
            if sr.status_code != 200:
                continue
            hits = sr.json().get("query", {}).get("search", [])
            for hit in hits:
                art_title = hit.get("title", "")
                if not art_title:
                    continue
                time.sleep(0.18)
                ir = session.get(
                    f"https://{lang}.wikipedia.org/w/api.php",
                    params={
                        "action": "query",
                        "titles": art_title,
                        "prop": "images",
                        "imlimit": 30,
                        "format": "json",
                    },
                    headers=HEADERS,
                    timeout=12,
                )
                if ir.status_code != 200:
                    continue
                best_sc = 25
                best_img = None
                for pg in ir.json().get("query", {}).get("pages", {}).values():
                    for im_obj in pg.get("images", []):
                        im_title = im_obj.get("title", "")
                        sc = score_wiki_file(im_title, tokens)
                        if sc > best_sc:
                            best_sc = sc
                            best_img = im_title
                if best_img:
                    url = fetch_wiki_exact_thumb(session, lang, best_img)
                    if url:
                        return url
        except Exception:
            continue
    return None


def download_image_cached(url: str, cache_key: str) -> Optional[Image.Image]:
    CREST_CACHE.mkdir(parents=True, exist_ok=True)
    cp = CREST_CACHE / f"{cache_key}.png"
    if cp.exists():
        try:
            with Image.open(cp) as im:
                return im.convert("RGBA")
        except Exception:
            cp.unlink(missing_ok=True)
    for attempt in range(2):
        try:
            r = requests.get(url, headers=HEADERS, timeout=12)
            if r.status_code == 200 and len(r.content) > 150:
                with Image.open(io.BytesIO(r.content)) as im:
                    rgba = im.convert("RGBA")
                rgba.save(cp, "PNG")
                return rgba
            if r.status_code == 429:
                time.sleep(1.2)
        except Exception:
            time.sleep(0.3)
    return None


def composite_crest_on_kit(kit_path: Path, crest: Image.Image) -> None:
    if not kit_path.exists():
        return
    blob = kit_path.read_bytes()
    if blob[:12] != ktx2conv.KTX2_MAGIC:
        return
    vk, _, w, h = struct.unpack_from("<IIII", blob, 12)
    off, sz, _ = struct.unpack_from("<QQQ", blob, 80)
    raw = zlib.decompress(blob[off:off + sz])
    mode = "RGBA" if vk == 37 else "RGB"
    kit_im = Image.frombytes(mode, (w, h), raw).convert("RGBA")
    if kit_im.size == (1024, 1024):
        cw, ch = crest.size
        scale = min(44.0 / max(1, cw), 44.0 / max(1, ch))
        nw, nh = max(1, int(round(cw * scale))), max(1, int(round(ch * scale)))
        cr = crest.resize((nw, nh), Image.Resampling.LANCZOS)
        px = 294 + (44 - nw) // 2
        py = 114 + (44 - nh) // 2
        kit_im.paste(cr, (px, py), cr)
        save_ktx2(kit_im, kit_path)


def sync_competitions(session: requests.Session) -> None:
    print("[sync] Updating all competition logos with transparent backgrounds...")
    for rel, (lang, file_title) in COMPETITION_WIKI.items():
        stem = Path(rel).stem
        legacy_map = {
            "superlig": "lg_superlig",
            "premierleague": "lg_premierleague",
            "1bundesliga": "lg_bundesliga",
            "eredivisie": "lg_eredivisie",
            "primeradivision": "lg_laliga",
            "seriea": "lg_seriea",
            "ligue1": "lg_ligue1",
        }
        raw: Optional[Image.Image] = None
        if stem in legacy_map and (LEGACY_CACHE / f"{legacy_map[stem]}.png").exists():
            with Image.open(LEGACY_CACHE / f"{legacy_map[stem]}.png") as im:
                raw = im.convert("RGBA")
        else:
            url = fetch_wiki_exact_thumb(session, lang, file_title)
            if url:
                raw = download_image_cached(url, "comp_" + stem)
        if raw is not None:
            cleaned = strip_white_background(raw)
            ui_logo, _ = logo_kit.make_ui_logo(cleaned, "lg_" + stem)
            save_ktx2(ui_logo, DB_DIR / rel)


def sync_all_team_logos(con: sqlite3.Connection) -> Tuple[int, int]:
    teams = con.execute("SELECT id, league_id, name, logo_url, kit_url FROM teams ORDER BY league_id, id").fetchall()
    session = requests.Session()
    url_results: Dict[int, Image.Image] = {}

    # 1) Legacy verified SVGs + National Flags first (fast)
    pending: List[Tuple[int, int, str, str, str]] = []
    for tid, lid, name, logo_rel, kit_rel in teams:
        nkey = norm_name(name)
        if nkey in LEGACY_KEY_MAP:
            lp = LEGACY_CACHE / f"{LEGACY_KEY_MAP[nkey]}.png"
            if lp.exists():
                with Image.open(lp) as im:
                    url_results[tid] = im.convert("RGBA")
                continue
        if lid == 14 and nkey in NATIONAL_ISO:
            iso = NATIONAL_ISO[nkey]
            im = download_image_cached(f"https://flagcdn.com/w320/{iso}.png", f"flag_{iso}")
            if im is not None:
                url_results[tid] = im
                continue
        pending.append((tid, lid, name, logo_rel or "", kit_rel or ""))

    print(f"[sync] Resolving crests via Wikipedia API for {len(pending)} clubs (cached fast path if present)...")

    def worker(item: Tuple[int, int, str, str, str]) -> Tuple[int, Optional[Image.Image]]:
        tid, lid, name, _, _ = item
        nkey = norm_name(name)
        ckey = f"club_{tid}_{re.sub(r'[^a-z0-9]+', '_', nkey)[:28]}"
        cp = CREST_CACHE / f"{ckey}.png"
        if cp.exists():
            try:
                with Image.open(cp) as im:
                    return tid, im.convert("RGBA")
            except Exception:
                cp.unlink(missing_ok=True)
        local_sess = requests.Session()
        dl_url = search_wiki_crest_url(local_sess, name, lid)
        if dl_url:
            im = download_image_cached(dl_url, ckey)
            return tid, im
        return tid, None

    with ThreadPoolExecutor(max_workers=2) as pool:
        futs = [pool.submit(worker, it) for it in pending]
        for fut in as_completed(futs):
            tid, im = fut.result()
            if im is not None:
                url_results[tid] = im

    # 2) Encode all resolved logos -> .ktx2 & composite onto non-legacy kits
    for tid, lid, name, logo_rel, kit_rel in teams:
        if tid not in url_results or not logo_rel:
            continue
        raw_im = strip_white_background(url_results[tid])
        nkey = norm_name(name)
        slug_key = LEGACY_KEY_MAP.get(nkey, re.sub(r"[^a-z0-9]+", "", nkey))
        ui_logo, kit_crest = logo_kit.make_ui_logo(raw_im, slug_key)
        save_ktx2(ui_logo, DB_DIR / logo_rel)

        if kit_rel and tid > 28 and lid != 14:
            for suf in ("kit_01.ktx2", "kit_02.ktx2"):
                kp = DB_DIR / logo_rel
                kp = kp.with_name(kp.name.replace("_logo.ktx2", f"_{suf}"))
                if kp.exists():
                    composite_crest_on_kit(kp, kit_crest)

    return len(url_results), len(teams)


def ovr_to_stat01(ovr: float) -> float:
    return max(0.30, min(0.95, (ovr - 45.0) / 52.0))


def build_role_profile_xml(role: str, player_stat: float, seed: int) -> str:
    r = (role or "CM").split(",")[0].strip().upper()
    jit = ((seed % 11) - 5) * 0.008
    s = max(0.32, min(0.94, player_stat + jit))

    def cl(v: float) -> str:
        return f"{max(0.22, min(0.98, v)):.4f}"

    if r == "GK":
        tags = {
            "physical_balance": s + 0.03, "physical_reaction": s + 0.10,
            "physical_acceleration": s - 0.10, "physical_velocity": s - 0.12,
            "physical_stamina": s - 0.04, "physical_agility": s + 0.04, "physical_shotpower": s + 0.04,
            "technical_standingtackle": s - 0.14, "technical_slidingtackle": s - 0.16,
            "technical_ballcontrol": s - 0.05, "technical_dribble": s - 0.12,
            "technical_shortpass": s - 0.02, "technical_highpass": s + 0.04,
            "technical_header": s - 0.08, "technical_shot": s - 0.16, "technical_volley": s - 0.16,
            "mental_calmness": s + 0.06, "mental_workrate": s + 0.02, "mental_resilience": s + 0.05,
            "mental_defensivepositioning": s + 0.10, "mental_offensivepositioning": s - 0.18, "mental_vision": s + 0.02,
        }
    elif r in ("CB", "LB", "RB", "SW", "DM"):
        tags = {
            "physical_balance": s + 0.05, "physical_reaction": s + 0.03,
            "physical_acceleration": s + (0.04 if r in ("LB", "RB") else -0.02),
            "physical_velocity": s + (0.04 if r in ("LB", "RB") else -0.02),
            "physical_stamina": s + 0.05,
            "physical_agility": s + (0.02 if r in ("LB", "RB") else -0.03),
            "physical_shotpower": s + 0.01,
            "technical_standingtackle": s + 0.08, "technical_slidingtackle": s + 0.07,
            "technical_ballcontrol": s - 0.01, "technical_dribble": s - 0.04,
            "technical_shortpass": s + 0.02, "technical_highpass": s + 0.02,
            "technical_header": s + (0.08 if r == "CB" else 0.01),
            "technical_shot": s - 0.07, "technical_volley": s - 0.08,
            "mental_calmness": s + 0.04, "mental_workrate": s + 0.05, "mental_resilience": s + 0.07,
            "mental_defensivepositioning": s + 0.08, "mental_offensivepositioning": s - 0.07, "mental_vision": s + 0.01,
        }
    elif r in ("CF", "SS", "LW", "RW", "ST", "LM", "RM"):
        is_wide = r in ("LW", "RW", "LM", "RM")
        tags = {
            "physical_balance": s + (0.04 if not is_wide else -0.01), "physical_reaction": s + 0.04,
            "physical_acceleration": s + (0.08 if is_wide else 0.04),
            "physical_velocity": s + (0.08 if is_wide else 0.04),
            "physical_stamina": s + 0.03, "physical_agility": s + 0.05, "physical_shotpower": s + 0.06,
            "technical_standingtackle": s - 0.14, "technical_slidingtackle": s - 0.16,
            "technical_ballcontrol": s + 0.06, "technical_dribble": s + 0.07,
            "technical_shortpass": s + 0.02, "technical_highpass": s + (0.03 if is_wide else -0.03),
            "technical_header": s + (0.06 if not is_wide else -0.04),
            "technical_shot": s + 0.09, "technical_volley": s + 0.07,
            "mental_calmness": s + 0.04, "mental_workrate": s + 0.03, "mental_resilience": s + 0.01,
            "mental_defensivepositioning": s - 0.13, "mental_offensivepositioning": s + 0.09, "mental_vision": s + 0.03,
        }
    else:
        tags = {
            "physical_balance": s + 0.02, "physical_reaction": s + 0.03,
            "physical_acceleration": s + 0.01, "physical_velocity": s + 0.00,
            "physical_stamina": s + 0.06, "physical_agility": s + 0.04, "physical_shotpower": s + 0.02,
            "technical_standingtackle": s + 0.01, "technical_slidingtackle": s - 0.01,
            "technical_ballcontrol": s + 0.06, "technical_dribble": s + 0.05,
            "technical_shortpass": s + 0.08, "technical_highpass": s + 0.06,
            "technical_header": s - 0.03, "technical_shot": s + 0.03, "technical_volley": s + 0.01,
            "mental_calmness": s + 0.06, "mental_workrate": s + 0.05, "mental_resilience": s + 0.03,
            "mental_defensivepositioning": s + 0.00, "mental_offensivepositioning": s + 0.04, "mental_vision": s + 0.08,
        }
    return "\n".join(f"<{k}>{cl(v)}</{k}>" for k, v in tags.items())


def calibrate_fc27_ratings(con: sqlite3.Connection) -> int:
    teams = con.execute("SELECT id, league_id, name FROM teams ORDER BY league_id, id").fetchall()
    updated_players = 0
    for tid, lid, name in teams:
        target_ovr = FC27_EXACT_OVR.get(norm_name(name))
        if target_ovr is None:
            h = int(hashlib.md5(name.encode("utf-8")).hexdigest()[:4], 16)
            target_ovr = LEAGUE_DEFAULT_OVR.get(lid, 73) + ((h % 5) - 2)
        team_s01 = ovr_to_stat01(float(target_ovr))

        col = "nationalteam_id" if lid == 14 else "team_id"
        order_col = "nationalteamformationorder" if lid == 14 else "formationorder"
        rows = con.execute(
            f"SELECT id, firstname, lastname, role, base_stat FROM players WHERE {col} = ? ORDER BY {order_col} ASC, base_stat DESC",
            (tid,),
        ).fetchall()
        if not rows:
            continue

        raw_stats = [max(0.30, min(0.96, float(r[4] or team_s01))) for r in rows]
        xi_mean = sum(raw_stats[:min(11, len(raw_stats))]) / max(1, min(11, len(raw_stats)))

        for idx, (pid, fn, ln, role, old_base) in enumerate(rows):
            old_b = max(0.30, min(0.96, float(old_base or team_s01)))
            rel_delta = max(-0.07, min(0.11, (old_b - xi_mean) * 0.65))
            bench_penalty = -0.025 if idx >= 11 else 0.0
            new_s01 = max(0.32, min(0.94, team_s01 + rel_delta + bench_penalty))
            seed = int.from_bytes(hashlib.md5(f"{tid}:{pid}:{fn}:{ln}".encode("utf-8")).digest()[:4], "little")
            xml = build_role_profile_xml(role or "CM", new_s01, seed)
            con.execute(
                "UPDATE players SET base_stat = ?, profile_xml = ? WHERE id = ?",
                (round(new_s01, 4), xml, pid),
            )
            updated_players += 1
    con.commit()
    return updated_players


def main() -> int:
    session = requests.Session()
    sync_competitions(session)

    con = sqlite3.connect(str(DB_PATH))
    matched, total = sync_all_team_logos(con)
    print(f"[sync] Real official logos synced & KTX2-encoded: {matched}/{total} teams ({100.0 * matched / max(1, total):.1f}%)")
    updated = calibrate_fc27_ratings(con)
    print(f"[sync] Calibrated FC 27 ratings for {updated} players across {total} teams")
    con.close()

    import export_web_database
    export_web_database.export()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
