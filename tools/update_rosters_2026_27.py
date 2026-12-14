#!/usr/bin/env python3
"""Update League-Soccer default database to 7 leagues, 22 clubs, and 396 players (2026/27)."""

from __future__ import annotations

import shutil
import sqlite3
from pathlib import Path
from typing import Dict, List, Tuple

STAT_NAMES: Tuple[str, ...] = (
    "physical_balance",
    "physical_reaction",
    "physical_acceleration",
    "physical_velocity",
    "physical_stamina",
    "physical_agility",
    "physical_shotpower",
    "technical_standingtackle",
    "technical_slidingtackle",
    "technical_ballcontrol",
    "technical_dribble",
    "technical_shortpass",
    "technical_highpass",
    "technical_header",
    "technical_shot",
    "technical_volley",
    "mental_calmness",
    "mental_workrate",
    "mental_resilience",
    "mental_defensivepositioning",
    "mental_offensivepositioning",
    "mental_vision",
)

VALID_HAIRSTYLES = {"bald", "short01", "short02", "medium01", "medium02", "long01"}
VALID_HAIRCOLORS = {"black", "brown", "darkblonde", "blonde", "red"}

FORMATION_4231 = (
    "<p1><position>-1.0,  0.0</position><role>GK</role></p1>"
    "<p2><position>-0.7,  0.75</position><role>LB</role></p2>"
    "<p3><position>-1.0,  0.25</position><role>CB</role></p3>"
    "<p4><position>-1.0, -0.25</position><role>CB</role></p4>"
    "<p5><position>-0.7, -0.75</position><role>RB</role></p5>"
    "<p6><position>-0.2,  0.3</position><role>CM</role></p6>"
    "<p7><position>-0.2, -0.3</position><role>CM</role></p7>"
    "<p8><position> 0.7,  0.9</position><role>LM</role></p8>"
    "<p9><position> 0.2,  0.0</position><role>AM</role></p9>"
    "<p10><position>0.7, -0.9</position><role>RM</role></p10>"
    "<p11><position>1.0,  0.0</position><role>CF</role></p11>"
)

FORMATION_433 = (
    "<p1><position> -1.0,  0.0 </position><role>GK</role></p1>"
    "<p2><position> -0.7,  0.75</position><role>LB</role></p2>"
    "<p3><position> -1.0,  0.25</position><role>CB</role></p3>"
    "<p4><position> -1.0, -0.25</position><role>CB</role></p4>"
    "<p5><position> -0.7, -0.75</position><role>RB</role></p5>"
    "<p6><position>  0.0,  0.5 </position><role>CM</role></p6>"
    "<p7><position> -0.2,  0.0 </position><role>CM</role></p7>"
    "<p8><position>  0.0, -0.5 </position><role>CM</role></p8>"
    "<p9><position>  0.6,  0.75 </position><role>LM</role></p9>"
    "<p10><position> 1.0,  0.0 </position><role>CF</role></p10>"
    "<p11><position> 0.6, -0.75 </position><role>RM</role></p11>"
)

DEFAULT_TACTICS = (
    "<dribble_centermagnet>0.480000</dribble_centermagnet>\n"
    "<dribble_offensiveness>0.700000</dribble_offensiveness>\n"
    "<position_defense_depth_factor>0.600000</position_defense_depth_factor>\n"
    "<position_defense_microfocus_strength>0.700000</position_defense_microfocus_strength>\n"
    "<position_defense_midfieldfocus>0.600000</position_defense_midfieldfocus>\n"
    "<position_defense_sidefocus_strength>0.400000</position_defense_sidefocus_strength>\n"
    "<position_defense_width_factor>0.540000</position_defense_width_factor>\n"
    "<position_offense_depth_factor>0.600000</position_offense_depth_factor>\n"
    "<position_offense_microfocus_strength>0.560000</position_offense_microfocus_strength>\n"
    "<position_offense_midfieldfocus>0.800000</position_offense_midfieldfocus>\n"
    "<position_offense_sidefocus_strength>0.320000</position_offense_sidefocus_strength>\n"
    "<position_offense_width_factor>0.800000</position_offense_width_factor>\n"
)

COUNTRIES = [
    (1, 1, "England"),
    (2, 1, "Germany"),
    (3, 1, "Netherlands"),
    (4, 1, "Spain"),
    (5, 1, "Turkey"),
    (6, 1, "Italy"),
    (7, 1, "France"),
]

LEAGUES = [
    (1, 1, "Premier League", "images_competitions/premierleague.png"),
    (2, 2, "Bundesliga", "images_competitions/1bundesliga.png"),
    (3, 3, "Eredivisie", "images_competitions/eredivisie.png"),
    (4, 4, "La Liga", "images_competitions/primeradivision.png"),
    (5, 5, "Süper Lig", "images_competitions/superlig.png"),
    (6, 6, "Serie A", "images_competitions/seriea.png"),
    (7, 7, "Ligue 1", "images_competitions/ligue1.png"),
]

# New teams (IDs 9..22; IDs 1..8 already exist in teams table)
NEW_TEAMS = [
    (9, 1, "Manchester City", "images_teams/premierleague/mancity_logo.png", "images_teams/premierleague/mancity", FORMATION_433, "MCI", "108, 171, 221", "255, 255, 255"),
    (10, 1, "Liverpool", "images_teams/premierleague/liverpool_logo.png", "images_teams/premierleague/liverpool", FORMATION_4231, "LIV", "200, 16, 46", "255, 255, 255"),
    (11, 1, "Chelsea", "images_teams/premierleague/chelsea_logo.png", "images_teams/premierleague/chelsea", FORMATION_4231, "CHE", "3, 70, 148", "255, 255, 255"),
    (12, 2, "Bayer Leverkusen", "images_teams/1bundesliga/bayerleverkusen_logo.png", "images_teams/1bundesliga/bayerleverkusen", FORMATION_4231, "B04", "227, 34, 33", "20, 20, 20"),
    (13, 4, "Atlético Madrid", "images_teams/primeradivision/atleticomadrid_logo.png", "images_teams/primeradivision/atleticomadrid", FORMATION_433, "ATM", "203, 53, 36", "255, 255, 255"),
    (14, 5, "Galatasaray", "images_teams/superlig/galatasaray_logo.png", "images_teams/superlig/galatasaray", FORMATION_4231, "GS", "169, 4, 50", "253, 185, 18"),
    (15, 5, "Fenerbahçe", "images_teams/superlig/fenerbahce_logo.png", "images_teams/superlig/fenerbahce", FORMATION_4231, "FB", "0, 45, 114", "255, 237, 0"),
    (16, 5, "Beşiktaş", "images_teams/superlig/besiktas_logo.png", "images_teams/superlig/besiktas", FORMATION_4231, "BJK", "255, 255, 255", "20, 20, 20"),
    (17, 5, "Trabzonspor", "images_teams/superlig/trabzonspor_logo.png", "images_teams/superlig/trabzonspor", FORMATION_4231, "TS", "122, 17, 45", "59, 171, 224"),
    (18, 6, "Inter Milan", "images_teams/seriea/intermilan_logo.png", "images_teams/seriea/intermilan", FORMATION_433, "INT", "1, 14, 128", "20, 20, 20"),
    (19, 6, "AC Milan", "images_teams/seriea/acmilan_logo.png", "images_teams/seriea/acmilan", FORMATION_4231, "ACM", "204, 16, 30", "20, 20, 20"),
    (20, 6, "Juventus", "images_teams/seriea/juventus_logo.png", "images_teams/seriea/juventus", FORMATION_433, "JUV", "255, 255, 255", "20, 20, 20"),
    (21, 6, "Napoli", "images_teams/seriea/napoli_logo.png", "images_teams/seriea/napoli", FORMATION_433, "NAP", "18, 160, 215", "255, 255, 255"),
    (22, 7, "Paris Saint-Germain", "images_teams/ligue1/psg_logo.png", "images_teams/ligue1/psg", FORMATION_433, "PSG", "0, 65, 112", "218, 41, 28"),
]

ARCHETYPES: Dict[str, Dict[str, float]] = {
    "GK": {
        "physical_balance": 0.64, "physical_reaction": 0.88, "physical_acceleration": 0.50,
        "physical_velocity": 0.44, "physical_stamina": 0.54, "physical_agility": 0.68,
        "physical_shotpower": 0.66, "technical_standingtackle": 0.24, "technical_slidingtackle": 0.24,
        "technical_ballcontrol": 0.40, "technical_dribble": 0.24, "technical_shortpass": 0.62,
        "technical_highpass": 0.72, "technical_header": 0.26, "technical_shot": 0.30,
        "technical_volley": 0.24, "mental_calmness": 0.62, "mental_workrate": 0.56,
        "mental_resilience": 0.62, "mental_defensivepositioning": 0.90,
        "mental_offensivepositioning": 0.14, "mental_vision": 0.58,
    },
    "CB": {
        "physical_balance": 0.76, "physical_reaction": 0.64, "physical_acceleration": 0.48,
        "physical_velocity": 0.52, "physical_stamina": 0.58, "physical_agility": 0.46,
        "physical_shotpower": 0.56, "technical_standingtackle": 0.78, "technical_slidingtackle": 0.74,
        "technical_ballcontrol": 0.48, "technical_dribble": 0.30, "technical_shortpass": 0.52,
        "technical_highpass": 0.48, "technical_header": 0.76, "technical_shot": 0.26,
        "technical_volley": 0.20, "mental_calmness": 0.56, "mental_workrate": 0.58,
        "mental_resilience": 0.60, "mental_defensivepositioning": 0.80,
        "mental_offensivepositioning": 0.22, "mental_vision": 0.50,
    },
    "FB": {
        "physical_balance": 0.54, "physical_reaction": 0.56, "physical_acceleration": 0.66,
        "physical_velocity": 0.68, "physical_stamina": 0.68, "physical_agility": 0.58,
        "physical_shotpower": 0.50, "technical_standingtackle": 0.62, "technical_slidingtackle": 0.60,
        "technical_ballcontrol": 0.54, "technical_dribble": 0.50, "technical_shortpass": 0.58,
        "technical_highpass": 0.60, "technical_header": 0.42, "technical_shot": 0.34,
        "technical_volley": 0.26, "mental_calmness": 0.50, "mental_workrate": 0.64,
        "mental_resilience": 0.54, "mental_defensivepositioning": 0.60,
        "mental_offensivepositioning": 0.44, "mental_vision": 0.52,
    },
    "DM": {
        "physical_balance": 0.66, "physical_reaction": 0.60, "physical_acceleration": 0.50,
        "physical_velocity": 0.50, "physical_stamina": 0.70, "physical_agility": 0.50,
        "physical_shotpower": 0.56, "technical_standingtackle": 0.68, "technical_slidingtackle": 0.62,
        "technical_ballcontrol": 0.58, "technical_dribble": 0.44, "technical_shortpass": 0.68,
        "technical_highpass": 0.62, "technical_header": 0.52, "technical_shot": 0.42,
        "technical_volley": 0.32, "mental_calmness": 0.60, "mental_workrate": 0.68,
        "mental_resilience": 0.60, "mental_defensivepositioning": 0.70,
        "mental_offensivepositioning": 0.34, "mental_vision": 0.64,
    },
    "CM": {
        "physical_balance": 0.54, "physical_reaction": 0.56, "physical_acceleration": 0.54,
        "physical_velocity": 0.54, "physical_stamina": 0.66, "physical_agility": 0.56,
        "physical_shotpower": 0.54, "technical_standingtackle": 0.52, "technical_slidingtackle": 0.46,
        "technical_ballcontrol": 0.64, "technical_dribble": 0.56, "technical_shortpass": 0.70,
        "technical_highpass": 0.64, "technical_header": 0.42, "technical_shot": 0.48,
        "technical_volley": 0.38, "mental_calmness": 0.58, "mental_workrate": 0.62,
        "mental_resilience": 0.56, "mental_defensivepositioning": 0.52,
        "mental_offensivepositioning": 0.50, "mental_vision": 0.68,
    },
    "AM": {
        "physical_balance": 0.46, "physical_reaction": 0.56, "physical_acceleration": 0.60,
        "physical_velocity": 0.58, "physical_stamina": 0.56, "physical_agility": 0.66,
        "physical_shotpower": 0.56, "technical_standingtackle": 0.30, "technical_slidingtackle": 0.24,
        "technical_ballcontrol": 0.72, "technical_dribble": 0.68, "technical_shortpass": 0.70,
        "technical_highpass": 0.62, "technical_header": 0.34, "technical_shot": 0.60,
        "technical_volley": 0.48, "mental_calmness": 0.58, "mental_workrate": 0.52,
        "mental_resilience": 0.50, "mental_defensivepositioning": 0.32,
        "mental_offensivepositioning": 0.66, "mental_vision": 0.74,
    },
    "W": {
        "physical_balance": 0.48, "physical_reaction": 0.56, "physical_acceleration": 0.74,
        "physical_velocity": 0.74, "physical_stamina": 0.58, "physical_agility": 0.70,
        "physical_shotpower": 0.56, "technical_standingtackle": 0.26, "technical_slidingtackle": 0.22,
        "technical_ballcontrol": 0.68, "technical_dribble": 0.74, "technical_shortpass": 0.58,
        "technical_highpass": 0.58, "technical_header": 0.34, "technical_shot": 0.60,
        "technical_volley": 0.46, "mental_calmness": 0.50, "mental_workrate": 0.54,
        "mental_resilience": 0.48, "mental_defensivepositioning": 0.26,
        "mental_offensivepositioning": 0.66, "mental_vision": 0.58,
    },
    "ST": {
        "physical_balance": 0.62, "physical_reaction": 0.62, "physical_acceleration": 0.64,
        "physical_velocity": 0.66, "physical_stamina": 0.54, "physical_agility": 0.56,
        "physical_shotpower": 0.70, "technical_standingtackle": 0.20, "technical_slidingtackle": 0.18,
        "technical_ballcontrol": 0.62, "technical_dribble": 0.56, "technical_shortpass": 0.48,
        "technical_highpass": 0.38, "technical_header": 0.66, "technical_shot": 0.78,
        "technical_volley": 0.64, "mental_calmness": 0.58, "mental_workrate": 0.50,
        "mental_resilience": 0.52, "mental_defensivepositioning": 0.18,
        "mental_offensivepositioning": 0.78, "mental_vision": 0.48,
    },
}


def build_profile_xml(archetype: str, overrides: Dict[str, float] | None = None) -> str:
    raw = dict(ARCHETYPES[archetype])
    if overrides:
        for k, v in overrides.items():
            if k not in raw:
                raise KeyError(f"Unknown stat override '{k}'")
            raw[k] = v

    vals = {k: max(0.12, min(0.95, float(raw[k]))) for k in STAT_NAMES}
    for _ in range(12):
        delta = 0.5 - (sum(vals.values()) / len(STAT_NAMES))
        if abs(delta) < 1e-7:
            break
        vals = {k: max(0.12, min(0.95, v + delta)) for k, v in vals.items()}

    residual = (0.5 * len(STAT_NAMES)) - sum(vals.values())
    if abs(residual) > 1e-6:
        adjustable = [k for k in STAT_NAMES if 0.13 < vals[k] < 0.94]
        if adjustable:
            step = residual / len(adjustable)
            for k in adjustable:
                vals[k] = max(0.12, min(0.95, vals[k] + step))

    return "".join(f"<{k}>{vals[k]:.6f}</{k}>\n" for k in STAT_NAMES)


def p(
    first: str,
    last: str,
    role: str,
    age: int,
    base_stat: float,
    archetype: str,
    skin: int,
    hair: str,
    haircolor: str,
    height: float,
    weight: float,
    overrides: Dict[str, float] | None = None,
) -> dict:
    return {
        "firstname": first,
        "lastname": last,
        "role": role,
        "age": age,
        "base_stat": base_stat,
        "archetype": archetype,
        "skincolor": skin,
        "hairstyle": hair,
        "haircolor": haircolor,
        "height": height,
        "weight": weight,
        "overrides": overrides or {},
    }


ROSTERS: Dict[int, List[dict]] = {
    # [1] Ajax (4-2-3-1)
    1: [
        p("Marc-André", "ter Stegen", "GK", 34, 0.68, "GK", 1, "short02", "darkblonde", 1.87, 85.0, {"technical_shortpass": 0.72}),
        p("Caio", "Henrique", "D/WB L", 29, 0.64, "FB", 2, "short01", "black", 1.78, 71.0, {"technical_highpass": 0.68}),
        p("Thilo", "Kehrer", "D RC", 30, 0.64, "CB", 2, "short01", "black", 1.86, 78.0),
        p("Ko", "Itakura", "D C, DM", 29, 0.64, "CB", 1, "short01", "black", 1.88, 76.0, {"technical_shortpass": 0.60}),
        p("Anton", "Gaaei", "D/WB R", 24, 0.61, "FB", 1, "short02", "blonde", 1.83, 74.0),
        p("Yves", "Bissouma", "DM", 30, 0.65, "DM", 4, "short01", "black", 1.82, 79.0, {"physical_stamina": 0.76}),
        p("Branco", "van den Boomen", "DM, M C", 31, 0.63, "CM", 1, "short02", "brown", 1.91, 83.0, {"technical_highpass": 0.74}),
        p("Simon", "Adingra", "AM RL", 24, 0.65, "W", 4, "short01", "black", 1.75, 68.0, {"physical_velocity": 0.80, "physical_acceleration": 0.80}),
        p("Julian", "Brandt", "AM RLC", 30, 0.66, "AM", 1, "medium01", "blonde", 1.85, 76.0, {"mental_vision": 0.78}),
        p("Viktor", "Tsygankov", "AM R", 29, 0.65, "W", 1, "short02", "darkblonde", 1.78, 72.0, {"technical_shot": 0.66}),
        p("Tolu", "Arokodare", "ST", 26, 0.64, "ST", 4, "short01", "black", 1.97, 89.0, {"technical_header": 0.78, "physical_balance": 0.76}),
        p("Maarten", "Paes", "GK", 28, 0.60, "GK", 1, "short02", "brown", 1.92, 84.0),
        p("Ahmetcan", "Kaplan", "D C", 23, 0.62, "CB", 1, "short02", "black", 1.89, 79.0),
        p("Youri", "Baas", "D LC", 23, 0.61, "CB", 1, "short02", "darkblonde", 1.82, 74.0),
        p("Oscar", "Gloukh", "AM C", 22, 0.65, "AM", 1, "short02", "black", 1.70, 65.0, {"technical_dribble": 0.74}),
        p("Davy", "Klaassen", "M C", 33, 0.61, "CM", 1, "short02", "blonde", 1.79, 72.0, {"mental_offensivepositioning": 0.62}),
        p("Mika", "Godts", "AM L", 21, 0.63, "W", 1, "medium01", "darkblonde", 1.76, 68.0),
        p("Marcos", "Leonardo", "ST", 23, 0.64, "ST", 2, "short01", "black", 1.75, 71.0, {"physical_agility": 0.68}),
    ],
    # [2] Arsenal (4-2-3-1)
    2: [
        p("David", "Raya", "GK", 31, 0.71, "GK", 1, "short01", "black", 1.83, 80.0, {"physical_reaction": 0.90, "technical_highpass": 0.76}),
        p("Piero", "Hincapié", "D LC", 24, 0.69, "FB", 2, "short01", "black", 1.84, 77.0, {"technical_standingtackle": 0.72}),
        p("Gabriel", "Magalhães", "D C", 28, 0.72, "CB", 3, "short01", "black", 1.90, 84.0, {"technical_header": 0.84, "physical_balance": 0.82}),
        p("William", "Saliba", "D C", 25, 0.73, "CB", 3, "short01", "black", 1.92, 85.0, {"physical_velocity": 0.64, "mental_defensivepositioning": 0.86}),
        p("Ben", "White", "D RC", 29, 0.70, "FB", 1, "short02", "brown", 1.86, 78.0, {"mental_calmness": 0.64}),
        p("Declan", "Rice", "DM, M C", 27, 0.73, "DM", 1, "short02", "brown", 1.88, 82.0, {"physical_stamina": 0.80, "technical_standingtackle": 0.74}),
        p("Bruno", "Guimarães", "M C, DM", 29, 0.72, "CM", 2, "short01", "black", 1.82, 76.0, {"technical_shortpass": 0.76, "mental_vision": 0.74}),
        p("Eberechi", "Eze", "AM LC", 28, 0.70, "W", 4, "short01", "black", 1.78, 72.0, {"technical_dribble": 0.78, "technical_ballcontrol": 0.74}),
        p("Martin", "Ødegaard", "AM C", 27, 0.73, "AM", 1, "medium01", "blonde", 1.78, 69.0, {"mental_vision": 0.84, "technical_shortpass": 0.80}),
        p("Bukayo", "Saka", "AM R", 25, 0.74, "W", 4, "short01", "black", 1.78, 72.0, {"technical_dribble": 0.78, "mental_calmness": 0.66, "technical_shot": 0.68}),
        p("Viktor", "Gyökeres", "ST", 28, 0.72, "ST", 1, "short02", "brown", 1.89, 86.0, {"physical_balance": 0.78, "physical_shotpower": 0.78, "technical_shot": 0.82}),
        p("Kepa", "Arrizabalaga", "GK", 32, 0.66, "GK", 1, "short02", "black", 1.88, 83.0),
        p("Jurriën", "Timber", "D RLC", 25, 0.69, "FB", 3, "short01", "black", 1.79, 77.0),
        p("Riccardo", "Calafiori", "D LC", 24, 0.68, "FB", 1, "long01", "brown", 1.88, 82.0),
        p("Martín", "Zubimendi", "DM, M C", 27, 0.71, "DM", 1, "short02", "brown", 1.81, 74.0, {"mental_calmness": 0.70, "technical_shortpass": 0.76}),
        p("Mikel", "Merino", "M C", 30, 0.68, "CM", 1, "short02", "black", 1.89, 82.0, {"technical_header": 0.66}),
        p("Noni", "Madueke", "AM R", 24, 0.67, "W", 4, "short01", "black", 1.82, 75.0, {"physical_acceleration": 0.78}),
        p("Kai", "Havertz", "AM C, ST", 27, 0.69, "ST", 1, "medium01", "brown", 1.93, 83.0, {"mental_offensivepositioning": 0.76}),
    ],
    # [3] FC Barcelona (4-3-3)
    3: [
        p("Joan", "García", "GK", 25, 0.70, "GK", 1, "short02", "brown", 1.91, 83.0, {"physical_reaction": 0.90}),
        p("Alejandro", "Balde", "D/WB L", 23, 0.70, "FB", 3, "short01", "black", 1.75, 69.0, {"physical_velocity": 0.82, "physical_acceleration": 0.82}),
        p("Pau", "Cubarsí", "D C", 19, 0.72, "CB", 1, "short02", "brown", 1.84, 76.0, {"technical_shortpass": 0.70, "mental_calmness": 0.74}),
        p("Ronald", "Araújo", "D RC", 27, 0.71, "CB", 2, "short01", "black", 1.92, 86.0, {"physical_velocity": 0.68, "physical_balance": 0.82}),
        p("Jules", "Koundé", "D RC", 28, 0.71, "FB", 3, "short01", "black", 1.80, 75.0, {"technical_standingtackle": 0.72, "physical_stamina": 0.74}),
        p("", "Pedri", "M C, AM C", 24, 0.74, "CM", 1, "short02", "black", 1.74, 64.0, {"technical_ballcontrol": 0.80, "technical_shortpass": 0.82, "mental_vision": 0.84}),
        p("Frenkie", "de Jong", "M C, DM", 29, 0.71, "CM", 1, "medium01", "blonde", 1.81, 74.0, {"technical_dribble": 0.70, "technical_shortpass": 0.78}),
        p("Dani", "Olmo", "AM RLC", 28, 0.71, "AM", 1, "short02", "brown", 1.79, 72.0, {"technical_ballcontrol": 0.76, "mental_vision": 0.76}),
        p("", "Raphinha", "AM RL", 29, 0.73, "W", 2, "short01", "black", 1.76, 68.0, {"technical_shot": 0.70, "mental_workrate": 0.70, "physical_velocity": 0.78}),
        p("Karim", "Adeyemi", "ST, AM RL", 24, 0.69, "ST", 3, "short01", "black", 1.80, 72.0, {"physical_velocity": 0.88, "physical_acceleration": 0.90}),
        p("Lamine", "Yamal", "AM R", 19, 0.76, "W", 3, "short01", "black", 1.80, 72.0, {"technical_dribble": 0.86, "technical_ballcontrol": 0.84, "mental_vision": 0.78}),
        p("Wojciech", "Szczęsny", "GK", 36, 0.67, "GK", 1, "short02", "brown", 1.95, 90.0),
        p("Andreas", "Christensen", "D C, DM", 30, 0.67, "CB", 1, "short02", "blonde", 1.87, 80.0),
        p("João", "Cancelo", "D/WB RL", 32, 0.68, "FB", 2, "short01", "black", 1.82, 74.0, {"technical_dribble": 0.64, "technical_highpass": 0.70}),
        p("Marc", "Casadó", "DM, M C", 23, 0.68, "DM", 1, "short02", "brown", 1.72, 66.0, {"mental_workrate": 0.76}),
        p("", "Gavi", "M C, AM C", 22, 0.71, "CM", 1, "short02", "black", 1.73, 68.0, {"mental_workrate": 0.78, "mental_resilience": 0.72}),
        p("Fermín", "López", "AM C", 23, 0.69, "AM", 1, "short02", "brown", 1.74, 68.0, {"technical_shot": 0.68}),
        p("Anthony", "Gordon", "AM L, ST", 25, 0.69, "W", 1, "medium01", "blonde", 1.83, 73.0, {"physical_velocity": 0.82}),
    ],
    # [4] Bayern Munich (4-3-3)
    4: [
        p("Manuel", "Neuer", "GK", 40, 0.71, "GK", 1, "short02", "blonde", 1.93, 92.0, {"technical_shortpass": 0.74, "mental_calmness": 0.76}),
        p("Alphonso", "Davies", "D/WB L", 26, 0.71, "FB", 4, "short01", "black", 1.83, 75.0, {"physical_velocity": 0.90, "physical_acceleration": 0.90}),
        p("Jonathan", "Tah", "D C", 30, 0.70, "CB", 3, "short01", "black", 1.95, 94.0, {"physical_balance": 0.84}),
        p("Dayot", "Upamecano", "D C", 28, 0.71, "CB", 4, "bald", "black", 1.86, 86.0, {"physical_velocity": 0.66, "physical_balance": 0.82}),
        p("Konrad", "Laimer", "D/WB R, M C", 29, 0.69, "FB", 1, "short02", "brown", 1.80, 72.0, {"physical_stamina": 0.80, "mental_workrate": 0.78}),
        p("Aleksandar", "Pavlović", "DM, M C", 22, 0.70, "DM", 1, "short02", "brown", 1.88, 77.0, {"technical_shortpass": 0.76}),
        p("Joshua", "Kimmich", "DM, M C", 31, 0.73, "CM", 1, "short02", "darkblonde", 1.77, 73.0, {"technical_highpass": 0.78, "mental_vision": 0.80, "mental_workrate": 0.76}),
        p("Jamal", "Musiala", "AM RLC", 23, 0.75, "AM", 2, "short01", "black", 1.84, 72.0, {"technical_dribble": 0.86, "physical_agility": 0.82, "technical_ballcontrol": 0.82}),
        p("Luis", "Díaz", "AM L", 29, 0.71, "W", 2, "short01", "black", 1.78, 69.0, {"physical_acceleration": 0.80, "technical_dribble": 0.78}),
        p("Harry", "Kane", "ST", 33, 0.75, "ST", 1, "short02", "blonde", 1.88, 86.0, {"technical_shot": 0.88, "physical_shotpower": 0.82, "mental_vision": 0.68}),
        p("Michael", "Olise", "AM R", 25, 0.73, "W", 3, "short01", "black", 1.84, 74.0, {"technical_dribble": 0.78, "mental_vision": 0.74, "technical_highpass": 0.72}),
        p("Jonas", "Urbig", "GK", 23, 0.65, "GK", 1, "short02", "darkblonde", 1.89, 82.0),
        p("Min-jae", "Kim", "D C", 30, 0.69, "CB", 1, "short01", "black", 1.90, 84.0, {"physical_velocity": 0.64}),
        p("Nathaniel", "Brown", "D/WB L", 23, 0.66, "FB", 2, "short01", "black", 1.76, 70.0),
        p("Josip", "Stanišić", "D RC", 26, 0.67, "FB", 1, "short02", "brown", 1.87, 81.0),
        p("Ismael", "Saibari", "M C, AM C", 25, 0.67, "AM", 2, "short01", "black", 1.85, 78.0),
        p("Tom", "Bischof", "M C, AM C", 21, 0.66, "CM", 1, "medium01", "darkblonde", 1.76, 69.0),
        p("Serge", "Gnabry", "AM RL, ST", 31, 0.68, "W", 3, "short01", "black", 1.76, 75.0, {"technical_shot": 0.68}),
    ],
    # [5] Borussia Dortmund (4-3-3)
    5: [
        p("Gregor", "Kobel", "GK", 29, 0.71, "GK", 1, "short02", "brown", 1.95, 88.0, {"physical_reaction": 0.90}),
        p("Daniel", "Svensson", "D/WB L", 24, 0.65, "FB", 1, "medium01", "blonde", 1.83, 75.0),
        p("Nico", "Schlotterbeck", "D C", 27, 0.70, "CB", 1, "short02", "brown", 1.91, 86.0, {"technical_shortpass": 0.64}),
        p("Waldemar", "Anton", "D C", 30, 0.67, "CB", 1, "short02", "brown", 1.89, 84.0),
        p("Julian", "Ryerson", "D/WB RL", 29, 0.66, "FB", 1, "short02", "brown", 1.83, 79.0, {"physical_stamina": 0.76}),
        p("Felix", "Nmecha", "M C", 26, 0.67, "CM", 3, "short01", "black", 1.90, 82.0, {"physical_balance": 0.66}),
        p("Joey", "Veerman", "DM, M C", 28, 0.68, "CM", 1, "short02", "blonde", 1.85, 76.0, {"technical_highpass": 0.78, "mental_vision": 0.78}),
        p("Ioannis", "Konstantelias", "AM LC", 23, 0.67, "AM", 1, "medium01", "black", 1.78, 70.0, {"technical_dribble": 0.74}),
        p("Maximilian", "Beier", "AM L, ST", 24, 0.67, "W", 1, "short02", "blonde", 1.85, 74.0, {"physical_velocity": 0.78}),
        p("Serhou", "Guirassy", "ST", 30, 0.70, "ST", 4, "short01", "black", 1.87, 82.0, {"technical_shot": 0.80, "technical_header": 0.74}),
        p("Konstantinos", "Karetsas", "AM R, AM C", 19, 0.68, "W", 1, "medium01", "brown", 1.73, 66.0, {"technical_dribble": 0.78, "mental_vision": 0.70}),
        p("Alexander", "Meyer", "GK", 35, 0.61, "GK", 1, "short02", "brown", 1.95, 86.0),
        p("Ramy", "Bensebaini", "D LC", 31, 0.65, "FB", 2, "short01", "black", 1.87, 81.0),
        p("Joane", "Gadou", "D C", 19, 0.65, "CB", 4, "short01", "black", 1.95, 84.0),
        p("Jobe", "Bellingham", "M C, AM C", 21, 0.66, "CM", 2, "short01", "black", 1.91, 80.0),
        p("Marcel", "Sabitzer", "M C", 32, 0.66, "CM", 1, "medium01", "brown", 1.78, 74.0, {"physical_shotpower": 0.68}),
        p("Ethan", "Nwaneri", "AM RC", 19, 0.68, "AM", 4, "short01", "black", 1.76, 70.0, {"technical_dribble": 0.74}),
        p("Fábio", "Silva", "ST", 24, 0.65, "ST", 1, "medium01", "black", 1.85, 76.0),
    ],
    # [6] Manchester United (4-3-3)
    6: [
        p("Senne", "Lammens", "GK", 24, 0.66, "GK", 1, "short02", "brown", 1.93, 84.0),
        p("Patrick", "Dorgu", "D/WB L", 22, 0.66, "FB", 4, "short01", "black", 1.85, 77.0, {"physical_velocity": 0.78}),
        p("Lisandro", "Martínez", "D C", 28, 0.69, "CB", 1, "short01", "black", 1.75, 75.0, {"technical_standingtackle": 0.80, "technical_shortpass": 0.64}),
        p("Matthijs", "de Ligt", "D C", 27, 0.69, "CB", 1, "short02", "blonde", 1.89, 88.0, {"physical_balance": 0.82, "technical_header": 0.78}),
        p("Diogo", "Dalot", "D/WB RL", 27, 0.67, "FB", 2, "short01", "black", 1.83, 76.0),
        p("Carlos", "Baleba", "DM, M C", 22, 0.69, "DM", 4, "short01", "black", 1.78, 75.0, {"physical_stamina": 0.78, "physical_acceleration": 0.64}),
        p("Manuel", "Ugarte", "DM", 25, 0.67, "DM", 2, "short01", "black", 1.82, 77.0, {"technical_standingtackle": 0.76}),
        p("Bruno", "Fernandes", "AM C, M C", 32, 0.73, "AM", 1, "short02", "black", 1.79, 69.0, {"mental_vision": 0.84, "technical_highpass": 0.78, "physical_stamina": 0.72}),
        p("Matheus", "Cunha", "AM L, ST", 27, 0.69, "W", 2, "short01", "black", 1.83, 76.0, {"technical_dribble": 0.74, "technical_shot": 0.68}),
        p("Benjamin", "Šeško", "ST", 23, 0.70, "ST", 1, "short02", "brown", 1.95, 85.0, {"physical_velocity": 0.76, "physical_shotpower": 0.78, "technical_header": 0.74}),
        p("Bryan", "Mbeumo", "AM R, ST", 27, 0.69, "W", 3, "bald", "black", 1.71, 74.0, {"technical_shot": 0.68, "physical_acceleration": 0.78}),
        p("Karl", "Darlow", "GK", 36, 0.60, "GK", 1, "short02", "brown", 1.90, 84.0),
        p("Leny", "Yoro", "D C", 21, 0.69, "CB", 3, "short01", "black", 1.90, 80.0, {"physical_velocity": 0.64}),
        p("Noussair", "Mazraoui", "D/WB RL", 29, 0.67, "FB", 2, "short01", "black", 1.83, 74.0),
        p("Kobbie", "Mainoo", "M C", 21, 0.69, "CM", 3, "short01", "black", 1.80, 74.0, {"technical_ballcontrol": 0.74, "mental_calmness": 0.68}),
        p("Youri", "Tielemans", "M C", 29, 0.68, "CM", 2, "short01", "black", 1.76, 72.0, {"technical_highpass": 0.72, "physical_shotpower": 0.68}),
        p("Amad", "Diallo", "AM R", 24, 0.68, "W", 4, "short01", "black", 1.73, 66.0, {"technical_dribble": 0.76, "physical_agility": 0.78}),
        p("Marcus", "Rashford", "AM L, ST", 29, 0.68, "W", 3, "short01", "black", 1.85, 76.0, {"physical_velocity": 0.80, "physical_shotpower": 0.72}),
    ],
    # [7] PSV Eindhoven (4-3-3)
    7: [
        p("Nick", "Olij", "GK", 31, 0.63, "GK", 1, "short02", "brown", 1.87, 81.0),
        p("Mauro", "Júnior", "D/WB L, M C", 27, 0.63, "FB", 2, "short01", "black", 1.71, 68.0),
        p("Yarek", "Gąsiorowski", "D C", 21, 0.64, "CB", 1, "short02", "brown", 1.92, 82.0),
        p("Ryan", "Flamingo", "D C, DM", 23, 0.64, "CB", 1, "short02", "brown", 1.86, 79.0),
        p("Lutsharel", "Geertruida", "D RC, DM", 26, 0.66, "FB", 3, "short01", "black", 1.85, 79.0, {"technical_standingtackle": 0.68}),
        p("Paul", "Wanner", "AM C, M C", 20, 0.65, "AM", 1, "medium01", "darkblonde", 1.85, 73.0, {"mental_vision": 0.74}),
        p("Jerdy", "Schouten", "DM, M C", 29, 0.66, "DM", 1, "short02", "brown", 1.85, 78.0, {"technical_shortpass": 0.74, "mental_calmness": 0.68}),
        p("Guus", "Til", "AM C, M C", 28, 0.64, "CM", 1, "short02", "blonde", 1.86, 78.0, {"mental_offensivepositioning": 0.64}),
        p("Ruben", "van Bommel", "AM L", 22, 0.64, "W", 1, "medium01", "brown", 1.92, 78.0),
        p("Ricardo", "Pepi", "ST", 23, 0.65, "ST", 2, "short01", "black", 1.85, 77.0, {"technical_shot": 0.76}),
        p("Dennis", "Man", "AM R", 28, 0.64, "W", 1, "short02", "brown", 1.83, 74.0, {"technical_dribble": 0.74}),
        p("Matěj", "Kovář", "GK", 26, 0.62, "GK", 1, "short02", "brown", 1.96, 86.0),
        p("Sergiño", "Dest", "D/WB RL", 26, 0.65, "FB", 2, "short01", "black", 1.75, 69.0, {"technical_dribble": 0.68, "physical_velocity": 0.76}),
        p("Kiliann", "Sildillia", "D RC", 24, 0.63, "FB", 4, "short01", "black", 1.86, 79.0),
        p("Anass", "Salah-Eddine", "D/WB L", 24, 0.62, "FB", 2, "short01", "black", 1.76, 70.0),
        p("Ivan", "Perišić", "AM RL", 37, 0.64, "W", 1, "short02", "brown", 1.86, 80.0, {"technical_highpass": 0.68}),
        p("Alassane", "Pléa", "ST", 33, 0.63, "ST", 4, "short01", "black", 1.81, 79.0),
        p("Myron", "Boadu", "ST", 25, 0.62, "ST", 4, "short01", "black", 1.83, 73.0, {"physical_velocity": 0.76}),
    ],
    # [8] Real Madrid (4-2-3-1)
    8: [
        p("Thibaut", "Courtois", "GK", 34, 0.74, "GK", 1, "short02", "brown", 2.00, 96.0, {"physical_reaction": 0.92, "mental_defensivepositioning": 0.92}),
        p("Marc", "Cucurella", "D/WB L", 28, 0.69, "FB", 1, "long01", "black", 1.73, 66.0, {"physical_stamina": 0.78, "technical_standingtackle": 0.68}),
        p("Dean", "Huijsen", "D C", 21, 0.71, "CB", 1, "medium01", "blonde", 1.97, 87.0, {"technical_shortpass": 0.66, "technical_header": 0.80}),
        p("Ibrahima", "Konaté", "D C", 27, 0.71, "CB", 4, "short01", "black", 1.94, 95.0, {"physical_balance": 0.86, "physical_velocity": 0.64}),
        p("Trent", "Alexander-Arnold", "D/WB R", 28, 0.72, "FB", 3, "short01", "black", 1.80, 72.0, {"technical_highpass": 0.88, "mental_vision": 0.82, "technical_shortpass": 0.78}),
        p("Aurélien", "Tchouaméni", "DM, M C", 26, 0.71, "DM", 4, "short01", "black", 1.88, 82.0, {"physical_balance": 0.74, "technical_standingtackle": 0.74}),
        p("Federico", "Valverde", "M C, D R", 28, 0.73, "CM", 1, "short02", "brown", 1.82, 78.0, {"physical_stamina": 0.86, "physical_shotpower": 0.78, "physical_velocity": 0.74}),
        p("Vinícius", "Júnior", "AM L, ST", 26, 0.75, "W", 3, "short01", "black", 1.76, 73.0, {"physical_velocity": 0.88, "physical_acceleration": 0.90, "technical_dribble": 0.86}),
        p("Jude", "Bellingham", "AM C, M C", 23, 0.75, "AM", 3, "short01", "black", 1.86, 75.0, {"mental_offensivepositioning": 0.76, "physical_stamina": 0.74, "technical_shot": 0.70}),
        p("Arda", "Güler", "AM RC", 21, 0.71, "AM", 1, "short02", "black", 1.75, 70.0, {"mental_vision": 0.82, "technical_ballcontrol": 0.80, "technical_highpass": 0.74}),
        p("Kylian", "Mbappé", "ST, AM L", 27, 0.76, "ST", 3, "short01", "black", 1.78, 75.0, {"physical_velocity": 0.92, "physical_acceleration": 0.92, "technical_dribble": 0.78, "technical_shot": 0.84}),
        p("Andriy", "Lunin", "GK", 27, 0.68, "GK", 1, "short02", "brown", 1.91, 80.0),
        p("Éder", "Militão", "D C", 28, 0.71, "CB", 3, "short01", "black", 1.86, 78.0, {"physical_velocity": 0.66}),
        p("Antonio", "Rüdiger", "D C", 33, 0.70, "CB", 4, "short01", "black", 1.90, 86.0, {"physical_balance": 0.82}),
        p("Eduardo", "Camavinga", "DM, M C", 24, 0.71, "DM", 4, "long01", "black", 1.82, 74.0, {"technical_dribble": 0.62, "physical_agility": 0.66}),
        p("Bernardo", "Silva", "AM RC, M C", 32, 0.72, "AM", 1, "short02", "brown", 1.73, 64.0, {"technical_ballcontrol": 0.82, "mental_workrate": 0.72}),
        p("", "Rodrygo", "AM RL, ST", 25, 0.72, "W", 2, "short01", "black", 1.74, 64.0, {"technical_dribble": 0.78, "technical_shot": 0.68}),
        p("", "Endrick", "ST", 20, 0.70, "ST", 3, "short01", "black", 1.73, 72.0, {"physical_shotpower": 0.78, "physical_acceleration": 0.78}),
    ],
    # [9] Manchester City (4-3-3)
    9: [
        p("Gianluigi", "Donnarumma", "GK", 27, 0.73, "GK", 1, "short02", "black", 1.96, 90.0, {"physical_reaction": 0.92}),
        p("Rayan", "Aït-Nouri", "D/WB L", 25, 0.69, "FB", 2, "short01", "black", 1.80, 72.0, {"technical_dribble": 0.66}),
        p("Joško", "Gvardiol", "D LC", 24, 0.72, "CB", 1, "short02", "brown", 1.85, 80.0, {"physical_balance": 0.80, "technical_shortpass": 0.64}),
        p("Rúben", "Dias", "D C", 29, 0.73, "CB", 1, "short02", "black", 1.87, 82.0, {"mental_defensivepositioning": 0.86, "mental_calmness": 0.72}),
        p("Abdukodir", "Khusanov", "D RC", 22, 0.68, "FB", 1, "short01", "black", 1.86, 78.0, {"physical_velocity": 0.76}),
        p("Tijjani", "Reijnders", "M C, AM C", 28, 0.71, "CM", 2, "short01", "black", 1.85, 75.0, {"physical_stamina": 0.76, "technical_shortpass": 0.76}),
        p("", "Rodri", "DM, M C", 30, 0.76, "DM", 1, "short02", "brown", 1.91, 82.0, {"technical_shortpass": 0.82, "mental_calmness": 0.80, "mental_defensivepositioning": 0.80}),
        p("Phil", "Foden", "AM RLC", 26, 0.74, "AM", 1, "short01", "brown", 1.71, 69.0, {"technical_ballcontrol": 0.82, "technical_shot": 0.70}),
        p("Jérémy", "Doku", "AM RL", 24, 0.71, "W", 4, "short01", "black", 1.73, 66.0, {"physical_acceleration": 0.90, "technical_dribble": 0.86}),
        p("Erling", "Haaland", "ST", 26, 0.76, "ST", 1, "long01", "blonde", 1.95, 88.0, {"technical_shot": 0.88, "physical_shotpower": 0.88, "physical_velocity": 0.82, "physical_balance": 0.84}),
        p("", "Savinho", "AM RL", 22, 0.70, "W", 2, "short01", "black", 1.76, 70.0, {"technical_dribble": 0.80}),
        p("Gerónimo", "Rulli", "GK", 34, 0.66, "GK", 1, "short02", "brown", 1.89, 80.0),
        p("Marc", "Guéhi", "D C", 26, 0.70, "CB", 4, "short01", "black", 1.82, 79.0),
        p("Vitor", "Reis", "D C", 20, 0.67, "CB", 2, "short01", "black", 1.86, 76.0),
        p("Mateo", "Kovačić", "M C, DM", 32, 0.70, "CM", 1, "short02", "brown", 1.77, 78.0, {"technical_dribble": 0.72}),
        p("Nico", "González", "DM, M C", 24, 0.69, "DM", 1, "short02", "brown", 1.88, 82.0),
        p("Rayan", "Cherki", "AM RLC", 23, 0.71, "AM", 2, "short01", "black", 1.77, 71.0, {"technical_dribble": 0.84, "mental_vision": 0.78}),
        p("Antoine", "Semenyo", "AM RL, ST", 26, 0.69, "W", 4, "short01", "black", 1.85, 79.0, {"physical_shotpower": 0.76}),
    ],
    # [10] Liverpool (4-2-3-1)
    10: [
        p("", "Alisson", "GK", 34, 0.74, "GK", 1, "short02", "brown", 1.93, 91.0, {"physical_reaction": 0.92, "mental_calmness": 0.78}),
        p("Milos", "Kerkez", "D/WB L", 23, 0.69, "FB", 1, "short02", "brown", 1.80, 74.0, {"physical_stamina": 0.78, "physical_velocity": 0.78}),
        p("Virgil", "van Dijk", "D C", 35, 0.74, "CB", 3, "medium01", "black", 1.95, 92.0, {"technical_header": 0.86, "physical_balance": 0.86, "mental_calmness": 0.76}),
        p("Joe", "Gomez", "D RLC", 29, 0.68, "CB", 3, "short01", "black", 1.88, 77.0, {"physical_velocity": 0.64}),
        p("Jeremie", "Frimpong", "D/WB R, AM R", 26, 0.71, "FB", 4, "short01", "black", 1.72, 66.0, {"physical_velocity": 0.88, "physical_acceleration": 0.88}),
        p("Ryan", "Gravenberch", "DM, M C", 24, 0.72, "DM", 3, "short01", "black", 1.90, 82.0, {"technical_dribble": 0.66, "physical_balance": 0.74}),
        p("Alexis", "Mac Allister", "M C, AM C", 27, 0.72, "CM", 1, "short02", "red", 1.76, 72.0, {"technical_shortpass": 0.78, "mental_vision": 0.78}),
        p("Bradley", "Barcola", "AM L", 24, 0.72, "W", 3, "short01", "black", 1.82, 72.0, {"physical_velocity": 0.84, "technical_dribble": 0.80}),
        p("Florian", "Wirtz", "AM C, AM L", 23, 0.75, "AM", 1, "short02", "darkblonde", 1.77, 71.0, {"mental_vision": 0.84, "technical_ballcontrol": 0.84, "technical_dribble": 0.82}),
        p("Dominik", "Szoboszlai", "AM RC, M C", 26, 0.72, "AM", 1, "medium01", "brown", 1.86, 74.0, {"physical_shotpower": 0.80, "physical_stamina": 0.76}),
        p("Alexander", "Isak", "ST", 27, 0.74, "ST", 4, "short01", "black", 1.92, 77.0, {"technical_shot": 0.84, "technical_dribble": 0.70, "physical_velocity": 0.78}),
        p("Giorgi", "Mamardashvili", "GK", 26, 0.69, "GK", 1, "short02", "brown", 1.97, 88.0),
        p("Jérémy", "Jacquet", "D C", 21, 0.67, "CB", 4, "short01", "black", 1.90, 80.0),
        p("Andrew", "Robertson", "D/WB L", 32, 0.68, "FB", 1, "short02", "brown", 1.78, 64.0, {"technical_highpass": 0.76}),
        p("Wataru", "Endō", "DM", 33, 0.66, "DM", 1, "short01", "black", 1.78, 76.0),
        p("Harvey", "Elliott", "AM RC, M C", 23, 0.68, "AM", 1, "medium01", "blonde", 1.70, 68.0),
        p("Cody", "Gakpo", "AM L, ST", 27, 0.71, "W", 3, "short01", "black", 1.93, 76.0, {"technical_shot": 0.72}),
        p("Federico", "Chiesa", "AM RL, ST", 29, 0.69, "W", 1, "short02", "brown", 1.75, 70.0),
    ],
    # [11] Chelsea (4-2-3-1)
    11: [
        p("Emiliano", "Martínez", "GK", 34, 0.72, "GK", 1, "short02", "black", 1.95, 88.0, {"physical_reaction": 0.92, "mental_calmness": 0.74}),
        p("Jorrel", "Hato", "D LC", 20, 0.69, "FB", 3, "short01", "black", 1.82, 76.0, {"technical_shortpass": 0.66}),
        p("Levi", "Colwill", "D C", 23, 0.70, "CB", 3, "short01", "black", 1.87, 80.0, {"technical_shortpass": 0.66}),
        p("Wesley", "Fofana", "D C", 25, 0.70, "CB", 3, "short01", "black", 1.90, 82.0, {"physical_velocity": 0.66}),
        p("Reece", "James", "D/WB R", 27, 0.71, "FB", 3, "short01", "black", 1.80, 82.0, {"technical_highpass": 0.76, "physical_balance": 0.74}),
        p("Moisés", "Caicedo", "DM, M C", 25, 0.73, "DM", 3, "short01", "black", 1.78, 73.0, {"technical_standingtackle": 0.78, "physical_stamina": 0.82}),
        p("Enzo", "Fernández", "M C, DM", 25, 0.72, "CM", 1, "short02", "black", 1.78, 77.0, {"mental_vision": 0.80, "technical_highpass": 0.76}),
        p("Morgan", "Rogers", "AM LC, ST", 24, 0.70, "W", 3, "short01", "black", 1.87, 79.0, {"physical_balance": 0.68, "technical_dribble": 0.76}),
        p("Cole", "Palmer", "AM RC", 24, 0.74, "AM", 1, "short02", "brown", 1.89, 74.0, {"mental_calmness": 0.78, "mental_vision": 0.82, "technical_shot": 0.76}),
        p("Pedro", "Neto", "AM RL", 26, 0.70, "W", 2, "short01", "black", 1.72, 62.0, {"physical_velocity": 0.84, "physical_acceleration": 0.84}),
        p("", "João Pedro", "ST, AM C", 25, 0.70, "ST", 2, "short01", "black", 1.82, 74.0, {"technical_dribble": 0.70, "technical_shot": 0.78}),
        p("Robert", "Sánchez", "GK", 29, 0.66, "GK", 2, "short01", "black", 1.97, 90.0),
        p("Maxence", "Lacroix", "D C", 26, 0.68, "CB", 3, "short01", "black", 1.90, 81.0, {"physical_velocity": 0.68}),
        p("Malo", "Gusto", "D/WB R", 23, 0.68, "FB", 3, "short01", "black", 1.79, 74.0),
        p("Valentín", "Barco", "D/WB L, M C", 22, 0.66, "FB", 1, "medium01", "red", 1.72, 67.0),
        p("Roméo", "Lavia", "DM", 22, 0.68, "DM", 4, "short01", "black", 1.81, 75.0),
        p("", "Estêvão", "AM R", 19, 0.70, "W", 2, "short01", "black", 1.76, 65.0, {"technical_dribble": 0.82}),
        p("Liam", "Delap", "ST", 23, 0.68, "ST", 1, "short02", "brown", 1.86, 78.0, {"physical_balance": 0.76}),
    ],
    # [12] Bayer Leverkusen (4-2-3-1)
    12: [
        p("Mark", "Flekken", "GK", 33, 0.68, "GK", 1, "short02", "brown", 1.95, 84.0),
        p("Alejandro", "Grimaldo", "D/WB L", 31, 0.71, "FB", 1, "short02", "brown", 1.71, 67.0, {"technical_highpass": 0.82, "technical_shot": 0.62}),
        p("Edmond", "Tapsoba", "D C", 27, 0.70, "CB", 4, "short01", "black", 1.94, 83.0, {"technical_shortpass": 0.64}),
        p("Jarell", "Quansah", "D C", 23, 0.68, "CB", 3, "short01", "black", 1.90, 81.0),
        p("Loïc", "Badé", "D C", 26, 0.68, "CB", 4, "short01", "black", 1.91, 82.0),
        p("Granit", "Xhaka", "DM, M C", 34, 0.70, "DM", 1, "short02", "black", 1.85, 82.0, {"technical_highpass": 0.76, "physical_shotpower": 0.74}),
        p("Exequiel", "Palacios", "M C, DM", 28, 0.70, "CM", 2, "short01", "black", 1.77, 70.0, {"technical_standingtackle": 0.64}),
        p("Ernest", "Poku", "AM L, W", 22, 0.66, "W", 4, "short01", "black", 1.76, 70.0, {"physical_velocity": 0.82}),
        p("Malik", "Tillman", "AM C", 24, 0.69, "AM", 3, "short01", "black", 1.87, 74.0, {"technical_dribble": 0.74}),
        p("Nathan", "Tella", "AM R", 27, 0.67, "W", 4, "short01", "black", 1.73, 68.0, {"physical_velocity": 0.80}),
        p("Patrik", "Schick", "ST", 30, 0.70, "ST", 1, "short02", "brown", 1.91, 83.0, {"technical_shot": 0.80, "technical_header": 0.74}),
        p("Lukáš", "Hrádecký", "GK", 37, 0.65, "GK", 1, "short02", "brown", 1.92, 84.0),
        p("Jeanuel", "Belocian", "D LC", 21, 0.65, "CB", 4, "short01", "black", 1.82, 74.0),
        p("Arthur", "Augusto", "D/WB R", 23, 0.65, "FB", 2, "short01", "black", 1.75, 69.0),
        p("Robert", "Andrich", "DM, M C", 32, 0.68, "DM", 1, "short02", "blonde", 1.87, 84.0, {"physical_shotpower": 0.72}),
        p("Equi", "Fernández", "DM, M C", 24, 0.68, "DM", 2, "short01", "black", 1.78, 72.0),
        p("Ibrahim", "Maza", "AM C", 21, 0.67, "AM", 2, "short01", "black", 1.80, 72.0),
        p("Victor", "Boniface", "ST", 25, 0.69, "ST", 4, "short01", "black", 1.90, 88.0, {"physical_balance": 0.80}),
    ],
    # [13] Atlético Madrid (4-3-3)
    13: [
        p("Jan", "Oblak", "GK", 33, 0.73, "GK", 1, "short02", "brown", 1.88, 87.0, {"physical_reaction": 0.92, "mental_defensivepositioning": 0.92}),
        p("Matteo", "Ruggeri", "D/WB L", 24, 0.68, "FB", 1, "short02", "brown", 1.87, 78.0),
        p("Robin", "Le Normand", "D C", 30, 0.70, "CB", 1, "short02", "brown", 1.87, 80.0),
        p("Cristian", "Romero", "D C", 28, 0.72, "CB", 1, "short02", "black", 1.85, 79.0, {"technical_standingtackle": 0.84, "technical_slidingtackle": 0.80}),
        p("Marcos", "Llorente", "D/WB R, M C", 31, 0.70, "FB", 1, "short02", "blonde", 1.84, 74.0, {"physical_stamina": 0.84, "physical_velocity": 0.78}),
        p("Morten", "Hjulmand", "DM, M C", 27, 0.70, "DM", 1, "short02", "blonde", 1.85, 78.0, {"mental_workrate": 0.76}),
        p("Pablo", "Barrios", "M C, DM", 23, 0.70, "CM", 1, "short02", "black", 1.81, 73.0),
        p("Rodrigo", "De Paul", "M C, AM C", 32, 0.71, "CM", 1, "short01", "black", 1.80, 70.0, {"mental_vision": 0.76}),
        p("Kang-in", "Lee", "AM RLC", 25, 0.69, "W", 1, "short01", "black", 1.74, 70.0, {"technical_dribble": 0.78, "mental_vision": 0.76}),
        p("Julián", "Álvarez", "ST, AM C", 26, 0.74, "ST", 1, "short02", "black", 1.70, 71.0, {"technical_shot": 0.82, "mental_workrate": 0.74, "physical_agility": 0.78}),
        p("Giuliano", "Simeone", "AM R", 23, 0.68, "W", 1, "short02", "brown", 1.73, 70.0, {"mental_workrate": 0.80}),
        p("Juan", "Musso", "GK", 32, 0.66, "GK", 1, "short02", "brown", 1.91, 90.0),
        p("José María", "Giménez", "D C", 31, 0.70, "CB", 2, "short01", "black", 1.85, 79.0),
        p("Nahuel", "Molina", "D/WB R", 28, 0.68, "FB", 1, "short02", "black", 1.75, 70.0),
        p("", "Koke", "M C, DM", 34, 0.68, "CM", 1, "short02", "brown", 1.76, 77.0, {"mental_calmness": 0.72}),
        p("Conor", "Gallagher", "M C", 26, 0.69, "CM", 1, "short02", "blonde", 1.82, 74.0, {"physical_stamina": 0.82}),
        p("Alexander", "Sørloth", "ST", 31, 0.70, "ST", 1, "short02", "blonde", 1.95, 90.0, {"technical_header": 0.80, "physical_balance": 0.82}),
        p("Jonathan", "David", "ST", 26, 0.70, "ST", 4, "short01", "black", 1.78, 70.0, {"technical_shot": 0.78}),
    ],
    # [14] Galatasaray (4-2-3-1)
    14: [
        p("Uğurcan", "Çakır", "GK", 30, 0.69, "GK", 1, "short02", "brown", 1.91, 82.0, {"physical_reaction": 0.90}),
        p("Eren", "Elmalı", "D/WB L", 26, 0.65, "FB", 1, "short02", "black", 1.80, 73.0),
        p("Abdülkerim", "Bardakcı", "D C", 32, 0.68, "CB", 1, "short02", "black", 1.85, 81.0, {"technical_header": 0.78, "technical_shortpass": 0.62}),
        p("Davinson", "Sánchez", "D C", 30, 0.70, "CB", 4, "short01", "black", 1.87, 81.0, {"physical_velocity": 0.68, "physical_balance": 0.80}),
        p("Wilfried", "Singo", "D RC", 25, 0.69, "FB", 4, "short01", "black", 1.90, 82.0, {"physical_velocity": 0.80, "physical_balance": 0.76}),
        p("Lucas", "Torreira", "DM, M C", 30, 0.70, "DM", 2, "short01", "black", 1.66, 64.0, {"mental_workrate": 0.84, "technical_standingtackle": 0.76}),
        p("Gabriel", "Sara", "M C, AM C", 27, 0.69, "CM", 2, "short01", "black", 1.77, 74.0, {"technical_highpass": 0.76, "mental_vision": 0.76}),
        p("Barış Alper", "Yılmaz", "AM RL, ST", 26, 0.69, "W", 1, "short02", "brown", 1.86, 78.0, {"physical_balance": 0.74, "physical_velocity": 0.82, "physical_stamina": 0.78}),
        p("İlkay", "Gündoğan", "M C, AM C", 36, 0.70, "AM", 1, "short02", "black", 1.80, 80.0, {"mental_vision": 0.82, "mental_calmness": 0.78}),
        p("Leroy", "Sané", "AM RL", 30, 0.71, "W", 3, "short01", "black", 1.83, 75.0, {"physical_velocity": 0.84, "technical_dribble": 0.80}),
        p("Victor", "Osimhen", "ST", 27, 0.74, "ST", 4, "short01", "black", 1.86, 78.0, {"physical_velocity": 0.82, "technical_header": 0.80, "technical_shot": 0.84, "mental_offensivepositioning": 0.84}),
        p("Günay", "Güvenç", "GK", 35, 0.63, "GK", 1, "short02", "black", 1.87, 81.0),
        p("El Chadaille", "Bitshiabu", "D C", 21, 0.65, "CB", 4, "short01", "black", 1.96, 86.0),
        p("Kaan", "Ayhan", "D RC, DM", 32, 0.66, "CB", 1, "short02", "black", 1.85, 81.0),
        p("Mario", "Lemina", "DM, M C", 33, 0.68, "DM", 3, "short01", "black", 1.84, 80.0),
        p("Yunus", "Akgün", "AM RC", 26, 0.68, "W", 1, "short02", "black", 1.73, 68.0, {"technical_dribble": 0.78}),
        p("Roland", "Sallai", "AM RL", 29, 0.67, "W", 1, "short02", "brown", 1.82, 74.0),
        p("Mauro", "Icardi", "ST", 33, 0.70, "ST", 1, "short02", "black", 1.81, 75.0, {"technical_shot": 0.84, "mental_offensivepositioning": 0.84}),
    ],
    # [15] Fenerbahçe (4-2-3-1)
    15: [
        p("Dominik", "Livaković", "GK", 31, 0.68, "GK", 1, "short02", "brown", 1.88, 79.0, {"physical_reaction": 0.90}),
        p("Jayden", "Oosterwolde", "D LC", 25, 0.68, "FB", 3, "short01", "black", 1.89, 80.0, {"physical_velocity": 0.82, "physical_balance": 0.74}),
        p("Milan", "Škriniar", "D C", 31, 0.70, "CB", 1, "short02", "brown", 1.88, 80.0, {"technical_standingtackle": 0.80, "physical_balance": 0.82}),
        p("Çağlar", "Söyüncü", "D C", 30, 0.67, "CB", 1, "medium01", "brown", 1.85, 82.0),
        p("Mert", "Müldür", "D/WB RL", 27, 0.65, "FB", 1, "short02", "black", 1.88, 76.0),
        p("Sofyan", "Amrabat", "DM, M C", 30, 0.68, "DM", 2, "bald", "black", 1.85, 81.0, {"mental_workrate": 0.78}),
        p("", "Fred", "M C, DM", 33, 0.69, "CM", 3, "short01", "black", 1.69, 64.0, {"physical_stamina": 0.80, "mental_workrate": 0.78}),
        p("Kerem", "Aktürkoğlu", "AM RL", 28, 0.69, "W", 1, "short02", "black", 1.73, 68.0, {"physical_acceleration": 0.80, "technical_shot": 0.68}),
        p("Anderson", "Talisca", "AM C, ST", 32, 0.69, "AM", 3, "short01", "black", 1.90, 80.0, {"physical_shotpower": 0.82, "technical_shot": 0.76}),
        p("Mason", "Greenwood", "AM R, ST", 25, 0.70, "W", 3, "short01", "black", 1.81, 74.0, {"technical_shot": 0.76, "technical_dribble": 0.76}),
        p("Romelu", "Lukaku", "ST", 33, 0.70, "ST", 4, "short01", "black", 1.91, 94.0, {"physical_balance": 0.88, "physical_shotpower": 0.82, "technical_shot": 0.80}),
        p("İrfan Can", "Eğribayat", "GK", 28, 0.63, "GK", 1, "short02", "black", 1.93, 84.0),
        p("Diego", "Carlos", "D C", 33, 0.66, "CB", 3, "short01", "black", 1.86, 82.0),
        p("Rodrigo", "Becão", "D C", 30, 0.66, "CB", 1, "short02", "brown", 1.91, 84.0),
        p("İsmail", "Yüksek", "DM, M C", 27, 0.67, "DM", 1, "short02", "black", 1.83, 74.0, {"mental_workrate": 0.78}),
        p("Sebastian", "Szymański", "AM C, M C", 27, 0.68, "AM", 1, "short02", "blonde", 1.74, 66.0),
        p("İrfan Can", "Kahveci", "AM RC", 31, 0.66, "AM", 1, "short02", "black", 1.76, 70.0),
        p("Youssef", "En-Nesyri", "ST", 29, 0.68, "ST", 2, "short01", "black", 1.89, 77.0, {"technical_header": 0.82}),
    ],
    # [16] Beşiktaş (4-2-3-1)
    16: [
        p("Alexander", "Nübel", "GK", 30, 0.68, "GK", 1, "short02", "darkblonde", 1.93, 84.0),
        p("Yasin", "Özcan", "D LC", 20, 0.65, "FB", 1, "short02", "black", 1.85, 76.0),
        p("Tiago", "Djaló", "D C", 26, 0.67, "CB", 4, "short01", "black", 1.90, 81.0),
        p("Emirhan", "Topçu", "D C", 26, 0.65, "CB", 1, "short02", "black", 1.88, 79.0),
        p("Jonas", "Svensson", "D/WB R", 33, 0.63, "FB", 1, "short02", "blonde", 1.70, 68.0),
        p("Salih", "Özcan", "DM, M C", 28, 0.65, "DM", 1, "short02", "black", 1.83, 78.0),
        p("Orkun", "Kökçü", "M C, AM C", 25, 0.70, "CM", 1, "short02", "black", 1.75, 68.0, {"technical_highpass": 0.78, "mental_vision": 0.78, "physical_shotpower": 0.74}),
        p("Leandro", "Trossard", "AM L, ST", 32, 0.69, "W", 1, "short02", "brown", 1.72, 65.0, {"technical_shot": 0.72, "technical_dribble": 0.76}),
        p("Rafa", "Silva", "AM C, ST", 33, 0.69, "AM", 1, "short02", "black", 1.72, 66.0, {"physical_acceleration": 0.78, "technical_dribble": 0.78}),
        p("Milot", "Rashica", "AM RL", 30, 0.65, "W", 1, "short02", "brown", 1.77, 73.0),
        p("Dušan", "Vlahović", "ST", 26, 0.71, "ST", 1, "short02", "black", 1.90, 82.0, {"physical_shotpower": 0.82, "technical_shot": 0.82}),
        p("Doğan", "Alemdar", "GK", 24, 0.63, "GK", 1, "short02", "black", 1.92, 82.0),
        p("Gabriel", "Paulista", "D C", 36, 0.64, "CB", 2, "short01", "black", 1.87, 79.0),
        p("Kassoum", "Ouattara", "D/WB L", 22, 0.63, "FB", 4, "short01", "black", 1.76, 70.0),
        p("Wilfred", "Ndidi", "DM", 29, 0.67, "DM", 4, "short01", "black", 1.83, 74.0, {"technical_standingtackle": 0.76}),
        p("Gedson", "Fernandes", "M C", 27, 0.68, "CM", 3, "short01", "black", 1.83, 71.0, {"physical_stamina": 0.80, "technical_dribble": 0.68}),
        p("Fabio", "Miretti", "M C, AM C", 23, 0.66, "CM", 1, "medium01", "brown", 1.79, 71.0),
        p("Semih", "Kılıçsoy", "ST, AM L", 21, 0.67, "ST", 1, "short02", "black", 1.78, 74.0, {"physical_balance": 0.74}),
    ],
    # [17] Trabzonspor (4-2-3-1)
    17: [
        p("André", "Onana", "GK", 30, 0.68, "GK", 4, "short01", "black", 1.90, 93.0, {"technical_shortpass": 0.74}),
        p("Mustafa", "Eskihellaç", "D/WB L", 29, 0.62, "FB", 1, "short02", "black", 1.75, 70.0),
        p("Arseniy", "Batagov", "D C", 24, 0.64, "CB", 1, "short02", "brown", 1.85, 77.0),
        p("Stefan", "Savić", "D C", 35, 0.65, "CB", 1, "short02", "black", 1.87, 79.0),
        p("Pedro", "Malheiro", "D/WB R", 25, 0.64, "FB", 1, "short02", "brown", 1.79, 72.0),
        p("Batista", "Mendy", "DM, M C", 26, 0.66, "DM", 4, "short01", "black", 1.91, 82.0, {"physical_balance": 0.76}),
        p("Okay", "Yokuşlu", "DM, M C", 32, 0.64, "DM", 1, "short02", "black", 1.91, 82.0),
        p("Aral", "Şimşir", "AM L", 24, 0.65, "W", 1, "short02", "black", 1.76, 70.0, {"technical_dribble": 0.76}),
        p("Ernest", "Muçi", "AM C", 25, 0.65, "AM", 1, "short02", "black", 1.80, 72.0, {"physical_shotpower": 0.70}),
        p("Oleksandr", "Zubkov", "AM R", 30, 0.65, "W", 1, "short02", "brown", 1.82, 74.0),
        p("Franculino", "Djú", "ST", 22, 0.67, "ST", 4, "short01", "black", 1.82, 74.0, {"physical_velocity": 0.78, "technical_shot": 0.76}),
        p("Onuralp", "Çevikkan", "GK", 20, 0.60, "GK", 1, "short02", "brown", 1.91, 80.0),
        p("Cenk", "Özkacar", "D C", 26, 0.62, "CB", 1, "short02", "black", 1.90, 82.0),
        p("Serdar", "Saatçı", "D C", 23, 0.62, "CB", 1, "short02", "black", 1.90, 81.0),
        p("Ozan", "Tufan", "M C", 31, 0.62, "CM", 1, "short02", "black", 1.79, 75.0),
        p("Ruslan", "Malinovskyi", "AM C, M C", 33, 0.65, "AM", 1, "short02", "brown", 1.81, 79.0, {"physical_shotpower": 0.80}),
        p("Edin", "Višća", "AM R", 36, 0.64, "W", 1, "short02", "brown", 1.72, 68.0),
        p("Paul", "Onuachu", "ST", 32, 0.66, "ST", 4, "short01", "black", 2.01, 89.0, {"technical_header": 0.86, "physical_balance": 0.82}),
    ],
    # [18] Inter Milan (4-3-3)
    18: [
        p("Yann", "Sommer", "GK", 37, 0.70, "GK", 1, "medium01", "brown", 1.83, 79.0, {"physical_reaction": 0.90}),
        p("Federico", "Dimarco", "D/WB L", 29, 0.72, "FB", 1, "short02", "blonde", 1.75, 75.0, {"technical_highpass": 0.84, "technical_shot": 0.60}),
        p("Alessandro", "Bastoni", "D C", 27, 0.74, "CB", 1, "short02", "brown", 1.90, 75.0, {"technical_shortpass": 0.72, "mental_defensivepositioning": 0.84}),
        p("Benjamin", "Pavard", "D RC", 30, 0.70, "CB", 1, "medium01", "brown", 1.86, 76.0),
        p("Denzel", "Dumfries", "D/WB R", 30, 0.70, "FB", 3, "short01", "black", 1.88, 80.0, {"physical_stamina": 0.82, "technical_header": 0.68}),
        p("Nicolò", "Barella", "M C", 29, 0.74, "CM", 1, "short02", "brown", 1.75, 68.0, {"physical_stamina": 0.84, "mental_workrate": 0.82, "technical_shortpass": 0.78}),
        p("Hakan", "Çalhanoğlu", "DM, M C", 32, 0.73, "DM", 1, "short02", "black", 1.78, 76.0, {"technical_highpass": 0.84, "physical_shotpower": 0.80, "mental_vision": 0.82}),
        p("Davide", "Frattesi", "M C, AM C", 27, 0.69, "CM", 1, "short02", "brown", 1.78, 72.0, {"mental_offensivepositioning": 0.70}),
        p("Marcus", "Thuram", "ST, AM L", 29, 0.73, "W", 4, "short01", "black", 1.92, 90.0, {"physical_velocity": 0.82, "physical_balance": 0.78, "technical_shot": 0.74}),
        p("Lautaro", "Martínez", "ST", 29, 0.75, "ST", 1, "short02", "black", 1.74, 72.0, {"technical_shot": 0.84, "mental_offensivepositioning": 0.84, "physical_balance": 0.76}),
        p("Curtis", "Jones", "M C, AM LC", 25, 0.69, "CM", 3, "short01", "black", 1.85, 75.0),
        p("Josep", "Martínez", "GK", 28, 0.66, "GK", 1, "short02", "brown", 1.91, 82.0),
        p("Stefan", "de Vrij", "D C", 34, 0.68, "CB", 1, "short02", "brown", 1.89, 78.0),
        p("Yann", "Bisseck", "D C", 26, 0.69, "CB", 4, "short01", "black", 1.96, 87.0),
        p("Djed", "Spence", "D/WB RL", 26, 0.67, "FB", 4, "short01", "black", 1.84, 79.0),
        p("Piotr", "Zielinski", "M C, AM C", 32, 0.69, "CM", 1, "short02", "brown", 1.80, 75.0),
        p("Petar", "Sučić", "M C, DM", 23, 0.67, "CM", 1, "short02", "brown", 1.83, 75.0),
        p("Francesco Pio", "Esposito", "ST", 21, 0.66, "ST", 1, "short02", "brown", 1.91, 82.0),
    ],
    # [19] AC Milan (4-2-3-1)
    19: [
        p("Mike", "Maignan", "GK", 31, 0.73, "GK", 4, "short01", "black", 1.91, 89.0, {"physical_reaction": 0.92, "technical_highpass": 0.78}),
        p("Theo", "Hernández", "D/WB L", 29, 0.72, "FB", 1, "short02", "blonde", 1.84, 81.0, {"physical_velocity": 0.88, "physical_shotpower": 0.74}),
        p("Strahinja", "Pavlović", "D C", 25, 0.69, "CB", 1, "short02", "brown", 1.94, 85.0, {"physical_balance": 0.82}),
        p("Fikayo", "Tomori", "D C", 28, 0.70, "CB", 4, "short01", "black", 1.85, 79.0, {"physical_velocity": 0.72}),
        p("Álex", "Jiménez", "D/WB RL", 21, 0.66, "FB", 1, "short02", "black", 1.77, 70.0),
        p("Youssouf", "Fofana", "DM, M C", 27, 0.70, "DM", 4, "short01", "black", 1.85, 78.0),
        p("Adrien", "Rabiot", "M C, DM", 31, 0.71, "CM", 1, "long01", "brown", 1.92, 80.0, {"physical_stamina": 0.76}),
        p("Rafael", "Leão", "AM L, ST", 27, 0.74, "W", 4, "short01", "black", 1.88, 81.0, {"physical_velocity": 0.88, "physical_acceleration": 0.88, "technical_dribble": 0.84}),
        p("Samuele", "Ricci", "M C, DM", 25, 0.69, "CM", 1, "short02", "brown", 1.81, 74.0),
        p("Christian", "Pulisic", "AM RL, AM C", 28, 0.72, "W", 1, "short02", "brown", 1.77, 73.0, {"technical_dribble": 0.78, "technical_shot": 0.72}),
        p("Santiago", "Giménez", "ST", 25, 0.70, "ST", 2, "short01", "black", 1.82, 78.0, {"technical_shot": 0.80}),
        p("Marco", "Sportiello", "GK", 34, 0.63, "GK", 1, "short02", "brown", 1.92, 87.0),
        p("Malick", "Thiaw", "D C", 25, 0.68, "CB", 3, "short01", "black", 1.94, 83.0),
        p("Matteo", "Gabbia", "D C", 27, 0.67, "CB", 1, "short02", "brown", 1.85, 78.0),
        p("Diego", "Moreira", "D/WB L, AM L", 22, 0.66, "W", 3, "short01", "black", 1.79, 71.0),
        p("Yunus", "Musah", "M C", 24, 0.67, "CM", 4, "short01", "black", 1.78, 72.0),
        p("Omari", "Hutchinson", "AM RC", 23, 0.67, "W", 3, "short01", "black", 1.74, 68.0),
        p("Alphadjo", "Cissè", "AM C", 20, 0.65, "AM", 4, "short01", "black", 1.78, 70.0),
    ],
    # [20] Juventus (4-3-3)
    20: [
        p("Guglielmo", "Vicario", "GK", 30, 0.71, "GK", 1, "short02", "brown", 1.94, 83.0, {"physical_reaction": 0.92}),
        p("Andrea", "Cambiaso", "D/WB RL", 26, 0.70, "FB", 1, "short02", "brown", 1.82, 73.0, {"technical_shortpass": 0.68}),
        p("Jhon", "Lucumí", "D C", 28, 0.68, "CB", 4, "short01", "black", 1.87, 81.0),
        p("", "Bremer", "D C", 29, 0.73, "CB", 3, "short01", "black", 1.88, 84.0, {"technical_standingtackle": 0.84, "physical_balance": 0.84}),
        p("Pierre", "Kalulu", "D RC", 26, 0.69, "FB", 4, "short01", "black", 1.82, 78.0),
        p("Khéphren", "Thuram", "M C, DM", 25, 0.70, "CM", 4, "short01", "black", 1.92, 85.0, {"physical_balance": 0.76, "physical_stamina": 0.78}),
        p("Manuel", "Locatelli", "DM, M C", 28, 0.70, "DM", 1, "short02", "brown", 1.85, 75.0),
        p("Teun", "Koopmeiners", "AM C, M C", 28, 0.70, "CM", 1, "short02", "blonde", 1.84, 79.0, {"physical_shotpower": 0.76}),
        p("Kenan", "Yıldız", "AM LC, ST", 21, 0.72, "W", 1, "short02", "black", 1.85, 77.0, {"technical_dribble": 0.82, "technical_ballcontrol": 0.80, "technical_shot": 0.72}),
        p("Randal", "Kolo Muani", "ST, AM R", 28, 0.71, "ST", 4, "short01", "black", 1.87, 73.0, {"physical_velocity": 0.82}),
        p("Francisco", "Conceição", "AM R", 23, 0.69, "W", 1, "short02", "black", 1.70, 62.0, {"technical_dribble": 0.82, "physical_agility": 0.82}),
        p("Kamil", "Grabara", "GK", 27, 0.66, "GK", 1, "short02", "brown", 1.95, 86.0),
        p("Federico", "Gatti", "D C", 28, 0.68, "CB", 1, "short02", "brown", 1.90, 84.0),
        p("Renato", "Veiga", "D LC, DM", 23, 0.67, "CB", 3, "short01", "black", 1.90, 82.0),
        p("Weston", "McKennie", "M C, D R", 28, 0.68, "CM", 3, "short01", "black", 1.85, 84.0, {"physical_stamina": 0.80}),
        p("Nicolò", "Fagioli", "M C", 25, 0.67, "CM", 1, "short02", "brown", 1.78, 72.0),
        p("Timothy", "Weah", "D/WB R, AM R", 26, 0.67, "W", 4, "short01", "black", 1.83, 72.0, {"physical_velocity": 0.82}),
        p("Loïs", "Openda", "ST", 26, 0.70, "ST", 4, "short01", "black", 1.77, 75.0, {"physical_velocity": 0.84, "physical_acceleration": 0.86}),
    ],
    # [21] Napoli (4-3-3)
    21: [
        p("Alex", "Meret", "GK", 29, 0.69, "GK", 1, "short02", "brown", 1.90, 83.0),
        p("Mathías", "Olivera", "D/WB L", 29, 0.68, "FB", 2, "short01", "black", 1.84, 78.0),
        p("Alessandro", "Buongiorno", "D C", 27, 0.72, "CB", 1, "short02", "brown", 1.94, 83.0, {"technical_standingtackle": 0.82}),
        p("Benoît", "Badiashile", "D C", 25, 0.68, "CB", 4, "short01", "black", 1.94, 82.0),
        p("Giovanni", "Di Lorenzo", "D RC", 33, 0.70, "FB", 1, "short02", "brown", 1.83, 83.0),
        p("Scott", "McTominay", "M C, AM C", 30, 0.72, "CM", 1, "short02", "brown", 1.93, 88.0, {"physical_balance": 0.78, "mental_offensivepositioning": 0.72, "technical_shot": 0.70}),
        p("Stanislav", "Lobotka", "DM, M C", 32, 0.71, "DM", 1, "short02", "brown", 1.70, 68.0, {"technical_shortpass": 0.78, "mental_calmness": 0.74}),
        p("Kevin", "De Bruyne", "AM C, M C", 35, 0.73, "AM", 1, "short02", "blonde", 1.81, 70.0, {"mental_vision": 0.88, "technical_highpass": 0.88, "physical_shotpower": 0.80}),
        p("Noa", "Lang", "AM L", 27, 0.68, "W", 1, "short02", "blonde", 1.79, 68.0, {"technical_dribble": 0.78}),
        p("Rasmus", "Højlund", "ST", 23, 0.70, "ST", 1, "short02", "blonde", 1.91, 83.0, {"physical_velocity": 0.82, "physical_balance": 0.76}),
        p("David", "Neres", "AM RL", 29, 0.69, "W", 2, "short01", "black", 1.76, 66.0, {"technical_dribble": 0.80}),
        p("Vanja", "Milinković-Savić", "GK", 29, 0.67, "GK", 1, "bald", "black", 2.02, 92.0),
        p("Amir", "Rrahmani", "D C", 32, 0.68, "CB", 1, "short02", "black", 1.92, 85.0),
        p("Leonardo", "Spinazzola", "D/WB L", 33, 0.66, "FB", 1, "short02", "brown", 1.86, 75.0),
        p("André-Frank", "Zambo Anguissa", "M C, DM", 31, 0.71, "CM", 4, "short01", "black", 1.84, 78.0, {"physical_balance": 0.78}),
        p("Billy", "Gilmour", "DM, M C", 25, 0.67, "DM", 1, "short02", "brown", 1.70, 62.0),
        p("Matteo", "Politano", "AM R", 33, 0.68, "W", 1, "short02", "brown", 1.71, 67.0),
        p("Alisson", "Santos", "AM L", 24, 0.66, "W", 2, "short01", "black", 1.78, 71.0),
    ],
    # [22] Paris Saint-Germain (4-3-3)
    22: [
        p("Lucas", "Chevalier", "GK", 25, 0.71, "GK", 1, "short02", "brown", 1.89, 78.0, {"physical_reaction": 0.90}),
        p("Nuno", "Mendes", "D/WB L", 24, 0.73, "FB", 3, "short01", "black", 1.80, 70.0, {"physical_velocity": 0.86, "physical_acceleration": 0.86, "technical_standingtackle": 0.70}),
        p("Willian", "Pacho", "D C", 25, 0.72, "CB", 4, "short01", "black", 1.87, 81.0, {"technical_standingtackle": 0.82}),
        p("", "Marquinhos", "D C", 32, 0.72, "CB", 2, "short01", "black", 1.83, 75.0, {"mental_defensivepositioning": 0.84, "mental_calmness": 0.74}),
        p("Achraf", "Hakimi", "D/WB R", 28, 0.74, "FB", 2, "short01", "black", 1.81, 73.0, {"physical_velocity": 0.90, "physical_stamina": 0.84, "mental_offensivepositioning": 0.62}),
        p("João", "Neves", "M C, DM", 22, 0.73, "CM", 1, "short02", "brown", 1.74, 66.0, {"physical_stamina": 0.82, "mental_workrate": 0.82, "technical_shortpass": 0.78}),
        p("", "Vitinha", "M C, DM", 26, 0.75, "CM", 1, "short02", "brown", 1.72, 64.0, {"technical_ballcontrol": 0.84, "technical_shortpass": 0.84, "mental_vision": 0.84}),
        p("Fabián", "Ruiz", "M C", 30, 0.72, "CM", 1, "short02", "black", 1.89, 70.0, {"technical_shortpass": 0.78}),
        p("Khvicha", "Kvaratskhelia", "AM L", 25, 0.74, "W", 1, "medium01", "black", 1.83, 70.0, {"technical_dribble": 0.86, "technical_ballcontrol": 0.82, "technical_shot": 0.72}),
        p("Ferran", "Torres", "ST, AM RL", 26, 0.70, "ST", 1, "short02", "brown", 1.84, 77.0, {"mental_offensivepositioning": 0.78}),
        p("Ousmane", "Dembélé", "AM RL, ST", 29, 0.75, "W", 4, "short01", "black", 1.78, 67.0, {"physical_acceleration": 0.88, "technical_dribble": 0.86, "mental_vision": 0.78}),
        p("Matvey", "Safonov", "GK", 27, 0.67, "GK", 1, "short02", "brown", 1.92, 85.0),
        p("Illia", "Zabarnyi", "D C", 24, 0.69, "CB", 1, "short02", "brown", 1.89, 81.0),
        p("Lucas", "Beraldo", "D C", 23, 0.68, "CB", 1, "short02", "brown", 1.82, 74.0),
        p("Lucas", "Hernández", "D LC", 30, 0.69, "CB", 1, "short02", "black", 1.84, 79.0),
        p("Warren", "Zaïre-Emery", "M C, DM", 20, 0.71, "CM", 3, "short01", "black", 1.78, 68.0, {"physical_stamina": 0.78}),
        p("Désiré", "Doué", "AM RLC", 21, 0.72, "W", 4, "short01", "black", 1.81, 79.0, {"technical_dribble": 0.84, "physical_agility": 0.80}),
        p("Gonçalo", "Ramos", "ST", 25, 0.70, "ST", 1, "short02", "brown", 1.85, 79.0, {"technical_shot": 0.78}),
    ],
}


def validate_rosters() -> None:
    expected_ids = set(range(1, 23))
    if set(ROSTERS.keys()) != expected_ids:
        raise ValueError(f"Expected team IDs 1..22, got {sorted(ROSTERS.keys())}")
    seen_names = set()
    for team_id, players in ROSTERS.items():
        if len(players) != 18:
            raise ValueError(f"Team {team_id} has {len(players)} players, expected 18")
        if players[0]["role"] != "GK":
            raise ValueError(f"Team {team_id} slot 0 must be GK")
        for idx, pl in enumerate(players):
            full_name = f"{pl['firstname']} {pl['lastname']}".strip()
            if full_name in seen_names:
                raise ValueError(f"Duplicate player across teams: {full_name}")
            seen_names.add(full_name)
            if not pl["lastname"]:
                raise ValueError(f"Empty lastname for team {team_id} slot {idx}")
            if not (0.0 < pl["base_stat"] <= 1.0):
                raise ValueError(f"Invalid base_stat for {full_name}")
            if not (15 <= pl["age"] <= 45):
                raise ValueError(f"Invalid age for {full_name}")
            if not (1 <= pl["skincolor"] <= 4):
                raise ValueError(f"Invalid skincolor for {full_name}")
            if not (1.5 <= pl["height"] <= 2.1):
                raise ValueError(f"Invalid height for {full_name}")
            if pl["hairstyle"] not in VALID_HAIRSTYLES:
                raise ValueError(f"Invalid hairstyle for {full_name}: {pl['hairstyle']}")
            if pl["haircolor"] not in VALID_HAIRCOLORS:
                raise ValueError(f"Invalid haircolor for {full_name}: {pl['haircolor']}")


def apply_update(repo_root: Path) -> None:
    validate_rosters()
    db_path = repo_root / "data" / "databases" / "default" / "database.sqlite"
    if not db_path.exists():
        raise FileNotFoundError(f"Database not found: {db_path}")

    con = sqlite3.connect(db_path)
    try:
        cur = con.cursor()
        cur.execute("BEGIN")

        # Update countries and leagues cleanly
        cur.execute("DELETE FROM countries")
        cur.execute("DELETE FROM sqlite_sequence WHERE name='countries'")
        for cid, rid, cname in COUNTRIES:
            cur.execute("INSERT INTO countries (id, region_id, name) VALUES (?, ?, ?)", (cid, rid, cname))

        cur.execute("DELETE FROM leagues")
        cur.execute("DELETE FROM sqlite_sequence WHERE name='leagues'")
        for lid, cid, lname, llogo in LEAGUES:
            cur.execute(
                "INSERT INTO leagues (id, country_id, name, logo_url) VALUES (?, ?, ?, ?)",
                (lid, cid, lname, llogo),
            )

        # Keep teams 1..8 intact, replace teams >= 9
        cur.execute("DELETE FROM teams WHERE id >= 9")
        cur.execute("UPDATE sqlite_sequence SET seq = 8 WHERE name='teams'")
        for tid, lid, name, logo_url, kit_url, form_xml, shortname, c1, c2 in NEW_TEAMS:
            cur.execute(
                """
                INSERT INTO teams (
                    id, league_id, name, logo_url, kit_url,
                    formation_xml, formation_factory_xml,
                    tactics_xml, tactics_factory_xml,
                    shortname, color1, color2
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (tid, lid, name, logo_url, kit_url, form_xml, form_xml, DEFAULT_TACTICS, DEFAULT_TACTICS, shortname, c1, c2),
            )
        cur.execute("UPDATE sqlite_sequence SET seq = 22 WHERE name='teams'")

        # Replace players across all 22 teams
        cur.execute("DELETE FROM players")
        cur.execute("DELETE FROM sqlite_sequence WHERE name='players'")

        inserted = 0
        for team_id in sorted(ROSTERS.keys()):
            for order, pl in enumerate(ROSTERS[team_id]):
                xml = build_profile_xml(pl["archetype"], pl["overrides"])
                cur.execute(
                    """
                    INSERT INTO players (
                        team_id, nationalteam_id, firstname, lastname, role,
                        age, base_stat, profile_xml, skincolor, hairstyle,
                        haircolor, height, weight, formationorder,
                        nationalteamformationorder
                    ) VALUES (?, -1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, -1)
                    """,
                    (
                        team_id,
                        pl["firstname"],
                        pl["lastname"],
                        pl["role"],
                        pl["age"],
                        pl["base_stat"],
                        xml,
                        pl["skincolor"],
                        pl["hairstyle"],
                        pl["haircolor"],
                        pl["height"],
                        pl["weight"],
                        order,
                    ),
                )
                inserted += 1

        con.commit()
        integrity = cur.execute("PRAGMA integrity_check").fetchone()[0]
        if integrity != "ok":
            raise RuntimeError(f"SQLite integrity check failed: {integrity}")
        print(f"Updated {len(COUNTRIES)} countries, {len(LEAGUES)} leagues, {len(ROSTERS)} teams, {inserted} players in {db_path}")
    except Exception:
        con.rollback()
        raise
    finally:
        con.close()

    runtime_db = repo_root / "build-win" / "Release" / "databases" / "default" / "database.sqlite"
    if runtime_db.parent.exists():
        shutil.copy2(db_path, runtime_db)
        print(f"Synced runtime database to {runtime_db}")


if __name__ == "__main__":
    apply_update(Path(__file__).resolve().parent.parent)
