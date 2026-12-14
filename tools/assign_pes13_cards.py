#!/usr/bin/env python3
"""Assign authentic PES 2013 Skill Cards (S01-S21) and Playing Style Cards (P01-P18)
to all players in data/databases/default/database.sqlite, combining curated real-world
PES 2013 / football player profiles with position + profile_xml stat calibration.
"""

from __future__ import annotations

import sqlite3
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Dict, List, Tuple

# Curated player card overrides (matched by normalized full name or last name).
# Format: "full name": ("S-cards csv", "P-cards csv")
CURATED_CARDS: Dict[str, Tuple[str, str]] = {
    # Ajax
    "marc-andré ter stegen": ("S19,S20,S21", ""),
    "caio henrique": ("S02,S03", "P07,P17"),
    "yves bissouma": ("S10,S17", "P02,P08,P11"),
    "branco van den boomen": ("S02,S05,S13", "P06,P07,P10"),
    "julian brandt": ("S01,S11", "P01,P06,P14"),
    "viktor tsygankov": ("S05,S11", "P07,P09"),
    "simon adingra": ("S04,S06,S12", "P03,P04"),
    "davy klaassen": ("S01,S14,S18", "P08,P15"),
    "marcos leonardo": ("S18", "P12,P16"),
    # Arsenal
    "david raya": ("S19,S20,S21", ""),
    "william saliba": ("S17", "P15"),
    "gabriel magalhães": ("S14,S17", "P15"),
    "declan rice": ("S01,S05,S17", "P02,P08,P11,P15"),
    "bruno guimarães": ("S01,S02,S10,S11", "P06,P08,P11"),
    "eberechi eze": ("S06,S07,S08,S11", "P03,P05,P09"),
    "martin ødegaard": ("S01,S02,S06,S11", "P01,P06,P14,P15"),
    "bukayo saka": ("S02,S06,S11,S12", "P03,P05,P09"),
    "viktor gyökeres": ("S04,S05,S14", "P04,P12"),
    "kepa arrizabalaga": ("S19,S20", ""),
    "martín zubimendi": ("S01,S17", "P02,P06"),
    "mikel merino": ("S14,S17,S18", "P08"),
    "noni madueke": ("S04,S06,S12,S18", "P03,P09"),
    "kai havertz": ("S01,S14,S18", "P13,P14,P18"),
    # Barcelona
    "joan garcía": ("S19,S20", ""),
    "alejandro balde": ("S04,S06", "P04,P17"),
    "ronald araújo": ("S04,S17", "P11"),
    "jules koundé": ("S03,S17", "P17"),
    "pedri": ("S01,S07,S10,S11", "P01,P06,P14"),
    "frenkie de jong": ("S04,S06,S07,S10", "P05,P08"),
    "dani olmo": ("S01,S05,S11,S14", "P09,P14"),
    "raphinha": ("S02,S04,S05,S13", "P04,P07,P09,P18"),
    "karim adeyemi": ("S04,S12", "P04,P12"),
    "lamine yamal": ("S02,S06,S08,S11,S16", "P03,P05,P09"),
    "wojciech szczęsny": ("S19,S20", ""),
    "joão cancelo": ("S02,S06,S07,S18", "P07,P17"),
    "gavi": ("S01,S17,S18", "P08,P11,P18"),
    "anthony gordon": ("S04,S18", "P04,P09,P18"),
    # Bayern Munich
    "manuel neuer": ("S19,S20,S21", "P15"),
    "alphonso davies": ("S04,S06,S12", "P04,P17"),
    "dayot upamecano": ("S04,S17", "P11"),
    "konrad laimer": ("S04,S17", "P08,P11,P17"),
    "joshua kimmich": ("S01,S02,S03,S05", "P06,P07,P08,P15"),
    "jamal musiala": ("S06,S07,S10,S11,S12", "P03,P05,P09,P14"),
    "luis díaz": ("S04,S06,S08,S12", "P03,P05,P09"),
    "harry kane": ("S01,S05,S14,S15", "P06,P12,P15,P16"),
    "michael olise": ("S02,S05,S06,S11", "P03,P07,P09"),
    "serge gnabry": ("S04,S05,S18", "P09,P12"),
    # Borussia Dortmund
    "gregor kobel": ("S19,S20", "P15"),
    "nico schlotterbeck": ("S17", "P06"),
    "julian ryerson": ("S03,S17", "P11,P17"),
    "joey veerman": ("S02,S05", "P06,P07,P10"),
    "serhou guirassy": ("S14,S15", "P12,P16"),
    "marcel sabitzer": ("S05,S13,S18", "P08,P10"),
    "karim adeyemi": ("S04,S12", "P04,P12"),
    # Manchester United
    "lisandro martínez": ("S17", "P06,P11"),
    "matthijs de ligt": ("S14,S17", "P11"),
    "diogo dalot": ("S02,S03,S05", "P07,P17"),
    "manuel ugarte": ("S17", "P02,P11"),
    "bruno fernandes": ("S01,S02,S05,S11", "P06,P08,P10,P15"),
    "matheus cunha": ("S05,S06,S11", "P05,P09,P14"),
    "benjamin šeško": ("S04,S05,S14,S15", "P04,P12"),
    "bryan mbeumo": ("S04,S05", "P04,P09"),
    "kobbie mainoo": ("S07,S10,S11,S18", "P08"),
    "youri tielemans": ("S01,S05,S18", "P06,P10"),
    "amad diallo": ("S06,S11,S12,S18", "P03,P09"),
    "marcus rashford": ("S04,S05,S13,S18", "P04,P09,P10"),
    # PSV
    "jerdy schouten": ("S01,S17", "P02,P06,P15"),
    "sergiño dest": ("S06,S12,S18", "P03,P17"),
    "ivan perišić": ("S02,S05,S14,S18", "P07,P08,P18"),
    # Real Madrid
    "thibaut courtois": ("S19,S20", "P15"),
    "marc cucurella": ("S17", "P11,P17,P18"),
    "trent alexander-arnold": ("S01,S02,S03,S05", "P06,P07,P10,P17"),
    "aurélien tchouaméni": ("S05,S17", "P02,P10,P11"),
    "federico valverde": ("S04,S05,S13,S17", "P08,P10,P11,P15"),
    "vinícius júnior": ("S04,S06,S08,S09,S16", "P03,P04,P05,P09"),
    "jude bellingham": ("S01,S07,S10,S14,S16", "P08,P14,P15"),
    "arda güler": ("S01,S02,S05,S07,S11", "P01,P06,P09,P14"),
    "kylian mbappé": ("S04,S06,S08,S12,S14", "P03,P04,P09,P12"),
    "antonio rüdiger": ("S04,S05,S17", "P11"),
    "eduardo camavinga": ("S06,S10,S17,S18", "P08,P11"),
    "bernardo silva": ("S01,S07,S10,S11,S18", "P01,P08,P14,P18"),
    "rodrygo": ("S06,S11,S12,S18", "P03,P09,P14"),
    "endrick": ("S04,S05,S18", "P04,P12"),
    # Manchester City
    "gianluigi donnarumma": ("S19,S20", "P15"),
    "rayan aït-nouri": ("S06,S11,S12", "P03,P17"),
    "joško gvardiol": ("S05,S17", "P10,P17"),
    "rúben dias": ("S17", "P11,P15"),
    "tijjani reijnders": ("S01,S05,S11", "P08,P09"),
    "rodri": ("S01,S05,S17", "P02,P06,P10,P15"),
    "phil foden": ("S01,S05,S07,S11", "P05,P09,P10,P14"),
    "jérémy doku": ("S04,S06,S08,S12", "P03,P04,P05"),
    "erling haaland": ("S04,S05,S14,S15", "P04,P12,P16"),
    "savinho": ("S06,S08,S12", "P03,P04"),
    "mateo kovačić": ("S06,S07,S10,S18", "P05,P08"),
    "rayan cherki": ("S02,S06,S08,S11,S18", "P01,P03"),
    # Liverpool
    "alisson": ("S19,S20,S21", "P15"),
    "milos kerkez": ("S04,S17", "P04,P17"),
    "virgil van dijk": ("S14,S17", "P06,P15"),
    "jeremie frimpong": ("S04,S06,S12", "P04,P17"),
    "ryan gravenberch": ("S06,S07,S10", "P02,P08"),
    "alexis mac allister": ("S01,S05,S17", "P06,P08,P10"),
    "bradley barcola": ("S04,S06,S12", "P03,P04,P09"),
    "florian wirtz": ("S01,S06,S07,S11", "P01,P05,P09,P14"),
    "dominik szoboszlai": ("S02,S05,S13", "P06,P08,P10"),
    "alexander isak": ("S04,S06,S11,S16", "P04,P09,P12"),
    "giorgi mamardashvili": ("S19,S20", ""),
    "andrew robertson": ("S03,S17,S18", "P07,P17,P18"),
    "wataru endō": ("S17,S18", "P02,P11"),
    "cody gakpo": ("S05,S14,S18", "P09,P10"),
    "federico chiesa": ("S04,S05,S18", "P04,P09,P18"),
    # Chelsea
    "emiliano martínez": ("S19,S20,S21", "P15"),
    "reece james": ("S02,S03,S05,S17", "P06,P07,P17,P15"),
    "moisés caicedo": ("S01,S17", "P02,P08,P11"),
    "enzo fernández": ("S01,S05", "P06,P08,P10"),
    "cole palmer": ("S01,S02,S05,S11,S16", "P01,P06,P09,P14"),
    "pedro neto": ("S04,S06,S12", "P03,P04,P07"),
    "joão pedro": ("S06,S11,S14", "P13,P14"),
    "estêvão": ("S06,S08,S11,S12,S18", "P03,P05,P09"),
    # Bayer Leverkusen
    "alejandro grimaldo": ("S02,S05,S07", "P06,P07,P10,P17"),
    "granit xhaka": ("S01,S05,S17", "P02,P06,P10,P15"),
    "exequiel palacios": ("S01,S17", "P08,P11"),
    "patrik schick": ("S14,S15", "P12,P16"),
    "lukáš hrádecký": ("S19,S20", "P15"),
    "robert andrich": ("S05,S17,S18", "P02,P10,P11"),
    "victor boniface": ("S05,S06,S18", "P05,P12"),
    # Atlético Madrid
    "jan oblak": ("S19,S20", "P15"),
    "cristian romero": ("S14,S17", "P11"),
    "marcos llorente": ("S04,S17", "P04,P08,P17"),
    "morten hjulmand": ("S05,S17", "P02,P11"),
    "rodrigo de paul": ("S01,S02,S05", "P06,P08,P11"),
    "kang-in lee": ("S02,S06,S11", "P03,P07,P14"),
    "julián álvarez": ("S01,S04,S05,S14", "P04,P12,P18"),
    "josé maría giménez": ("S14,S17", "P11"),
    "koke": ("S01,S02,S18", "P06,P08,P15"),
    "conor gallagher": ("S17,S18", "P08,P11,P18"),
    "alexander sørloth": ("S14,S18", "P12,P16"),
    "jonathan david": ("S01,S18", "P12,P13,P18"),
    # Galatasaray
    "uğurcan çakır": ("S19,S20,S21", "P15"),
    "eren elmalı": ("S04,S17", "P17,P18"),
    "abdülkerim bardakcı": ("S05,S14,S17", "P06,P15"),
    "davinson sánchez": ("S04,S14,S17", "P11"),
    "wilfried singo": ("S04,S17", "P17"),
    "lucas torreira": ("S01,S17", "P02,P11,P15"),
    "gabriel sara": ("S02,S05,S11", "P06,P08,P10"),
    "barış alper yılmaz": ("S03,S04,S14", "P04,P08,P09,P18"),
    "ilkay gündoğan": ("S01,S10,S11", "P01,P06,P08,P14"),
    "leroy sané": ("S04,S05,S06,S12", "P03,P04,P09,P10"),
    "victor osimhen": ("S04,S14,S15", "P04,P12,P18"),
    "kaan ayhan": ("S03,S17,S18", "P02,P06"),
    "mario lemina": ("S04,S17,S18", "P08,P11"),
    "yunus akgün": ("S06,S11,S12,S18", "P03,P05,P09"),
    "roland sallai": ("S04,S14,S18", "P08,P18"),
    "mauro icardi": ("S01,S14,S15,S18", "P12,P15,P16"),
    # Fenerbahçe
    "dominik livaković": ("S19,S20", "P15"),
    "jayden oosterwolde": ("S04,S17", "P04,P17"),
    "milan škriniar": ("S14,S17", "P11,P15"),
    "çağlar söyüncü": ("S14,S17", "P11"),
    "mert müldür": ("S03,S17", "P17"),
    "sofyan amrabat": ("S03,S10,S17", "P02,P11"),
    "fred": ("S01,S10,S17", "P08,P11,P18"),
    "kerem aktürkoğlu": ("S04,S06,S12", "P04,P09,P14,P18"),
    "anderson talisca": ("S02,S05,S13,S14", "P09,P10,P14"),
    "mason greenwood": ("S02,S05,S06,S12", "P03,P09,P10"),
    "romelu lukaku": ("S04,S05,S14", "P12,P16"),
    "diego carlos": ("S17", "P11"),
    "rodrigo becão": ("S14,S17", "P11"),
    "ismail yüksek": ("S05,S17,S18", "P08,P11"),
    "sebastian szymański": ("S01,S05,S18", "P08,P10,P18"),
    "irfan can kahveci": ("S02,S05,S11,S18", "P01,P06,P07,P10"),
    "youssef en-nesyri": ("S14,S15,S18", "P04,P12,P16"),
    # Beşiktaş
    "alexander nübel": ("S19,S21", ""),
    "emirhan topçu": ("S17", "P11"),
    "jonas svensson": ("S03,S17", "P17,P18"),
    "salih özcan": ("S17", "P02,P11"),
    "orkun kökçü": ("S01,S05,S13", "P06,P08,P10,P15"),
    "leandro trossard": ("S01,S05,S11", "P09,P13,P14"),
    "rafa silva": ("S01,S04,S06,S11", "P04,P05,P09,P14"),
    "milot rashica": ("S04,S07", "P04,P07,P18"),
    "dušan vlahović": ("S05,S13,S14,S15", "P12,P16"),
    "gabriel paulista": ("S14,S17", "P11,P15"),
    "wilfred ndidi": ("S17,S18", "P02,P11"),
    "gedson fernandes": ("S04,S06,S17,S18", "P05,P08,P11"),
    "semih kılıçsoy": ("S05,S06,S11,S18", "P05,P09,P12"),
    # Trabzonspor
    "andré onana": ("S19,S20,S21", ""),
    "mustafa eskihellaç": ("S04,S17", "P04,P17"),
    "stefan savić": ("S17", "P11,P15"),
    "okay yokuşlu": ("S14,S17", "P02,P11"),
    "ernest muçi": ("S05,S06,S11", "P09,P10"),
    "ozan tufan": ("S05,S18", "P08,P10"),
    "ruslan malinovskyi": ("S05,S13,S18", "P06,P10"),
    "edin vişća": ("S01,S02,S04,S18", "P07,P09,P15"),
    "paul onuachu": ("S14,S15,S18", "P16"),
    # Inter Milan
    "yann sommer": ("S19,S20", "P15"),
    "federico dimarco": ("S02,S03,S05,S14", "P07,P10,P17"),
    "alessandro bastoni": ("S02,S17", "P06,P07"),
    "benjamin pavard": ("S14,S17", "P17"),
    "denzel dumfries": ("S04,S14", "P04,P17"),
    "nicolò barella": ("S01,S05,S14,S17", "P08,P11,P15"),
    "hakan çalhanoğlu": ("S01,S02,S05,S13", "P02,P06,P10,P15"),
    "davide frattesi": ("S14,S18", "P08,P12"),
    "marcus thuram": ("S04,S06,S14", "P04,P09,P13"),
    "lautaro martínez": ("S01,S05,S14,S15", "P12,P15,P16,P18"),
    "curtis jones": ("S07,S10,S11", "P08"),
    "piotr zielinski": ("S01,S05,S11,S18", "P08,P10,P14"),
    # AC Milan
    "mike maignan": ("S19,S20,S21", "P15"),
    "theo hernández": ("S04,S05,S13,S17", "P04,P10,P17"),
    "fikayo tomori": ("S04,S17", "P11"),
    "adrien rabiot": ("S05,S14,S17", "P08,P11"),
    "rafael leão": ("S04,S06,S08,S12", "P03,P04,P05,P09"),
    "christian pulisic": ("S01,S04,S06,S11", "P04,P09,P18"),
    "santiago giménez": ("S14,S15", "P12,P16"),
    # Juventus
    "guglielmo vicario": ("S19,S20", ""),
    "andrea cambiaso": ("S01,S07", "P06,P17"),
    "bremer": ("S14,S17", "P11,P15"),
    "manuel locatelli": ("S05,S17", "P02,P06,P15"),
    "teun koopmeiners": ("S05,S13", "P06,P08,P10"),
    "kenan yıldız": ("S02,S05,S06,S08,S11", "P03,P05,P09,P14"),
    "randal kolo muani": ("S04,S06", "P04,P12"),
    "francisco conceição": ("S04,S06,S08,S12", "P03,P05"),
    "weston mckennie": ("S03,S14,S17,S18", "P08,P18"),
    "timothy weah": ("S04,S18", "P04,P17"),
    "loïs openda": ("S04,S18", "P04,P12"),
    # Napoli
    "alex meret": ("S19,S20", ""),
    "scott mctominay": ("S05,S14,S17", "P08,P10,P11"),
    "stanislav lobotka": ("S01,S07,S10,S11", "P02"),
    "kevin de bruyne": ("S01,S02,S05,S13", "P06,P07,P10,P15"),
    "noa lang": ("S06,S08,S11", "P03,P05"),
    "rasmus højlund": ("S04,S14", "P04,P12"),
    "david neres": ("S06,S08,S12", "P03,P09"),
    "vanja milinković-savić": ("S19,S20,S21", ""),
    "andré-frank zambo anguissa": ("S14,S17,S18", "P08,P11"),
    "matteo politano": ("S02,S05,S18", "P07,P09"),
    # PSG
    "lucas chevalier": ("S19,S20", ""),
    "nuno mendes": ("S04,S06,S12,S17", "P04,P17"),
    "marquinhos": ("S14,S17", "P06,P15"),
    "achraf hakimi": ("S04,S05,S12", "P04,P07,P17"),
    "joão neves": ("S01,S07,S17", "P08,P11,P18"),
    "vitinha": ("S01,S05,S07,S11", "P01,P06,P08,P10"),
    "fabián ruiz": ("S01,S05", "P06,P08"),
    "khvicha kvaratskhelia": ("S05,S06,S08,S11,S12", "P03,P05,P09,P18"),
    "ferran torres": ("S01,S14", "P12,P13"),
    "ousmane dembélé": ("S02,S04,S06,S08,S12", "P03,P04,P05,P09"),
    "warren zaïre-emery": ("S04,S17,S18", "P08,P11"),
    "désiré doué": ("S06,S08,S11,S12,S18", "P03,P05,P09"),
    "gonçalo ramos": ("S14,S18", "P12,P16"),
}


def parse_stats(profile_xml: str) -> Dict[str, float]:
    out: Dict[str, float] = {}
    if not profile_xml or not profile_xml.strip():
        return out
    try:
        root = ET.fromstring(f"<root>{profile_xml}</root>")
        for elem in root:
            if elem.tag in ("skill_cards", "style_cards"):
                continue
            try:
                out[elem.tag] = float(elem.text or "0")
            except ValueError:
                pass
    except Exception:
        pass
    return out


def upsert_xml_cards(profile_xml: str, s_csv: str, p_csv: str) -> str:
    try:
        root = ET.fromstring(f"<root>{profile_xml or ''}</root>")
        for tag in ("skill_cards", "style_cards"):
            old = root.find(tag)
            if old is not None:
                root.remove(old)
        if s_csv:
            el_s = ET.SubElement(root, "skill_cards")
            el_s.text = s_csv
        if p_csv:
            el_p = ET.SubElement(root, "style_cards")
            el_p.text = p_csv
        parts = []
        for elem in root:
            parts.append(ET.tostring(elem, encoding="unicode", short_empty_elements=False))
        return "\n".join(parts)
    except Exception:
        return profile_xml or ""


def infer_role_and_stat_cards(
    role: str, age: int, base_stat: float, order: int, stats: Dict[str, float]
) -> Tuple[List[str], List[str]]:
    r = (role or "").upper()
    s: List[str] = []
    p: List[str] = []

    def g(key: str, default: float = 0.5) -> float:
        return stats.get(key, default)

    is_gk = "GK" in r
    is_fb = ("WB" in r) or ("D R" in r) or ("D L" in r) or ("D RLC" in r)
    is_cb = ("D C" in r or "D RC" in r or "D LC" in r) and not is_fb
    is_dm = "DM" in r
    is_winger = ("AM R" in r) or ("AM L" in r) or ("AM RL" in r) or ("W" in r)
    is_am = ("AM C" in r) or ("AM RLC" in r) or ("AM LC" in r) or ("AM RC" in r)
    is_cm = ("M C" in r) and not is_am
    is_st = "ST" in r

    if is_gk:
        if g("physical_reaction") >= 0.72 or base_stat >= 0.67:
            s.append("S19")
        if g("physical_agility") >= 0.62 or base_stat >= 0.69:
            s.append("S20")
        if g("technical_highpass") >= 0.65 or g("physical_shotpower") >= 0.65:
            s.append("S21")
        if age >= 30 and base_stat >= 0.70:
            p.append("P15")
        return s[:4], p[:2]

    # Universal skill thresholds anchored to real stats
    if g("technical_shortpass") >= 0.68 and (is_cm or is_am or is_st):
        s.append("S01")
    if g("technical_highpass") >= 0.72 and g("technical_shot") >= 0.64:
        s.append("S02")
    if is_fb and g("physical_balance") >= 0.64:
        s.append("S03")
    if g("physical_velocity") >= 0.74 and g("physical_acceleration") >= 0.74:
        s.append("S04")
    if g("physical_shotpower") >= 0.68 and g("technical_shot") >= 0.64:
        s.append("S05")
    if g("technical_dribble") >= 0.72 and (is_winger or is_am):
        s.append("S06")
    if g("technical_dribble") >= 0.70 and g("physical_agility") >= 0.70:
        s.append("S07")
    if g("technical_ballcontrol") >= 0.74 and (is_winger or is_am):
        s.append("S11")
    if is_winger and g("physical_agility") >= 0.72 and g("technical_dribble") >= 0.72:
        s.append("S12")
    if g("technical_volley") >= 0.66 and (is_st or is_am):
        s.append("S14")
    if is_st and g("technical_volley") >= 0.72 and g("physical_agility") >= 0.70:
        s.append("S15")
    if g("technical_slidingtackle") >= 0.66 or (is_cb or is_dm or is_fb):
        s.append("S17")
    if order >= 11 and (is_st or is_winger or is_am or is_cm):
        s.append("S18")

    # Playing styles by tactical archetype
    if is_fb:
        p.append("P17")
        if g("technical_highpass") >= 0.64:
            p.append("P07")
        elif g("physical_velocity") >= 0.72:
            p.append("P04")
    elif is_cb:
        if g("mental_workrate") >= 0.66:
            p.append("P11")
        if g("technical_highpass") >= 0.62:
            p.append("P06")
    elif is_dm:
        if g("mental_defensivepositioning") >= 0.66:
            p.append("P02")
        else:
            p.append("P11")
        if g("technical_highpass") >= 0.68:
            p.append("P06")
        elif g("mental_workrate") >= 0.68:
            p.append("P08")
    elif is_cm:
        if g("mental_workrate") >= 0.64:
            p.append("P08")
        if g("technical_highpass") >= 0.68:
            p.append("P06")
        if g("physical_shotpower") >= 0.68:
            p.append("P10")
    elif is_winger:
        if g("technical_dribble") >= 0.70:
            p.append("P03")
        if g("physical_velocity") >= 0.72:
            p.append("P04")
        else:
            p.append("P09")
        if g("mental_workrate") >= 0.68:
            p.append("P18")
    elif is_am:
        if g("mental_vision") >= 0.70 and g("physical_velocity") < 0.70:
            p.append("P01")
        else:
            p.append("P14")
        if g("technical_shot") >= 0.68:
            p.append("P10")
    elif is_st:
        if g("physical_velocity") >= 0.72:
            p.append("P12")
        else:
            p.append("P16")
        if g("mental_workrate") >= 0.68:
            p.append("P18")

    if age >= 30 and base_stat >= 0.70 and "P15" not in p:
        p.append("P15")

    return s[:5], p[:3]


def norm_name(s: str) -> str:
    return " ".join((s or "").lower().replace("i\u0307", "i").split())


def main() -> int:
    repo = Path(__file__).resolve().parents[1]
    db_path = repo / "data" / "databases" / "default" / "database.sqlite"
    conn = sqlite3.connect(str(db_path))

    existing_cols = {r[1] for r in conn.execute("PRAGMA table_info(players)")}
    if "skill_cards" not in existing_cols:
        conn.execute("ALTER TABLE players ADD COLUMN skill_cards TEXT DEFAULT ''")
    if "style_cards" not in existing_cols:
        conn.execute("ALTER TABLE players ADD COLUMN style_cards TEXT DEFAULT ''")

    rows = conn.execute(
        "SELECT id, firstname, lastname, role, age, base_stat, formationorder, profile_xml FROM players ORDER BY id"
    ).fetchall()

    curated_hits = 0
    for pid, first, last, role, age, base_stat, order, xml in rows:
        full = norm_name(f"{first or ''} {last or ''}")
        short = norm_name(last or "")

        if full in CURATED_CARDS:
            s_csv, p_csv = CURATED_CARDS[full]
            curated_hits += 1
        elif short in CURATED_CARDS:
            s_csv, p_csv = CURATED_CARDS[short]
            curated_hits += 1
        else:
            stats = parse_stats(xml or "")
            s_list, p_list = infer_role_and_stat_cards(
                role or "", age or 24, base_stat or 0.65, order if order is not None else 0, stats
            )
            s_csv = ",".join(s_list)
            p_csv = ",".join(p_list)

        new_xml = upsert_xml_cards(xml or "", s_csv, p_csv)
        conn.execute(
            "UPDATE players SET skill_cards = ?, style_cards = ?, profile_xml = ? WHERE id = ?",
            (s_csv, p_csv, new_xml, pid),
        )

    conn.commit()
    total = len(rows)
    with_s = conn.execute("SELECT COUNT(*) FROM players WHERE skill_cards != ''").fetchone()[0]
    with_p = conn.execute("SELECT COUNT(*) FROM players WHERE style_cards != ''").fetchone()[0]
    print(f"Updated {total} players ({curated_hits} curated profiles). Non-empty S: {with_s}, P: {with_p}")
    for sample_name in (
        "Çalhanoğlu",
        "Güler",
        "Yıldız",
        "Gündoğan",
        "Kahveci",
        "Yüksek",
        "Osimhen",
        "Icardi",
        "Talisca",
        "Kökçü",
        "Yamal",
        "Mbappé",
        "Neuer",
    ):
        for r in conn.execute(
            "SELECT firstname, lastname, role, skill_cards, style_cards FROM players WHERE lastname LIKE ?",
            (f"%{sample_name}%",),
        ):
            print("  SAMPLE:", r)
    conn.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
