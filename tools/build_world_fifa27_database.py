#!/usr/bin/env python3
"""
Expand data/databases/default/database.sqlite to 14 major world leagues, top clubs,
and 16 FIFA 27 National Teams (~71 teams, ~1,278 players) with crests, flags,
and Home/Away jersey kits rendered onto the 3D kit UV template.
"""

from __future__ import annotations

import math
import os
import sqlite3
import sys
from pathlib import Path
from typing import Dict, List, Tuple

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import update_real_logos_and_kits as kitgen  # noqa: E402
import update_rosters_2026_27 as roster_util  # noqa: E402

ROOT = Path(r"C:\Users\SaidNurs\.gemini\antigravity\scratch\League-Soccer")
DB_DIR = ROOT / "data" / "databases" / "default"
DB_PATH = DB_DIR / "database.sqlite"

TACTICS_BALANCED = roster_util.DEFAULT_TACTICS
FORM_4231 = roster_util.FORMATION_4231
FORM_433 = roster_util.FORMATION_433

NEW_REGIONS = [
    (2, "South America"),
    (3, "North America"),
    (4, "Asia"),
    (5, "Africa"),
    (6, "International"),
]

NEW_COUNTRIES = [
    (8, 1, "Portugal"),
    (9, 4, "Saudi Arabia"),
    (10, 3, "United States"),
    (11, 2, "Brazil"),
    (12, 2, "Argentina"),
    (13, 1, "Scotland"),
    (14, 6, "World"),
]

# New leagues 8..14
NEW_LEAGUES = [
    (8, 8, "Liga Portugal", "images_competitions/ligaportugal.png", (0, 128, 72), (242, 198, 42), "LIGA PT"),
    (9, 9, "Saudi Pro League", "images_competitions/saudipro.png", (12, 118, 56), (225, 190, 62), "SPL"),
    (10, 10, "Major League Soccer", "images_competitions/mls.png", (18, 44, 98), (224, 34, 48), "MLS"),
    (11, 11, "Brasileirão Série A", "images_competitions/brasileirao.png", (0, 134, 64), (255, 212, 20), "BRASIL"),
    (12, 12, "Liga Profesional", "images_competitions/ligaprofesional.png", (38, 152, 224), (242, 246, 252), "ARG"),
    (13, 13, "Scottish Premiership", "images_competitions/scottishprem.png", (12, 42, 112), (235, 240, 248), "SPFL"),
    (14, 14, "National Teams", "images_competitions/nationalteams.png", (196, 156, 46), (18, 36, 76), "WORLD"),
]

# Club/National squad definitions:
# (id, league_id, slug_folder, slug, name, shortname, c1, c2, pattern, away_c1, away_c2, formation, players)
# Player tuple: (first, last, role, age, base_ovr_0_to_1, height, skin)
EXTRA_TEAMS: List[dict] = [
    # --- Premier League extras (league_id=1) ---
    {
        "id": 23, "league_id": 1, "folder": "premierleague", "slug": "tottenham",
        "name": "Tottenham Hotspur", "short": "TOT",
        "c1": (244, 246, 250), "c2": (16, 30, 66), "pattern": "solid", "shorts": (16, 30, 66), "socks": (244, 246, 250),
        "ac1": (16, 30, 66), "ac2": (96, 196, 244), "formation": FORM_4231,
        "squad": [
            ("Guglielmo", "Vicario", "GK", 29, 0.85, 1.94, 1),
            ("Destiny", "Udogie", "LB", 23, 0.83, 1.86, 4),
            ("Micky", "van de Ven", "CB", 25, 0.86, 1.93, 1),
            ("Cristian", "Romero", "CB", 28, 0.86, 1.85, 2),
            ("Pedro", "Porro", "RB", 26, 0.84, 1.73, 2),
            ("Rodrigo", "Bentancur", "CM", 29, 0.82, 1.87, 2),
            ("Lucas", "Bergvall", "CM", 20, 0.81, 1.87, 1),
            ("Heung-Min", "Son", "LM", 33, 0.85, 1.83, 2),
            ("James", "Maddison", "AM", 29, 0.84, 1.75, 1),
            ("Brennan", "Johnson", "RM", 25, 0.82, 1.79, 2),
            ("Dominic", "Solanke", "CF", 28, 0.83, 1.87, 3),
            ("Antonin", "Kinsky", "GK", 23, 0.77, 1.90, 1),
            ("Radu", "Dragusin", "CB", 24, 0.79, 1.91, 1),
            ("Pape Matar", "Sarr", "CM", 23, 0.81, 1.85, 4),
            ("Dejan", "Kulusevski", "RM", 26, 0.85, 1.86, 1),
            ("Wilson", "Odobert", "LM", 21, 0.78, 1.82, 4),
            ("Mathys", "Tel", "CF", 21, 0.81, 1.83, 4),
            ("Archie", "Gray", "RB", 20, 0.79, 1.87, 1),
        ],
    },
    {
        "id": 24, "league_id": 1, "folder": "premierleague", "slug": "newcastle",
        "name": "Newcastle United", "short": "NEW",
        "c1": (20, 22, 26), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (242, 236, 212), "ac2": (22, 92, 68), "formation": FORM_433,
        "squad": [
            ("Nick", "Pope", "GK", 34, 0.83, 1.98, 1),
            ("Lewis", "Hall", "LB", 21, 0.82, 1.79, 1),
            ("Sven", "Botman", "CB", 26, 0.84, 1.95, 1),
            ("Marc", "Guehi", "CB", 25, 0.84, 1.82, 4),
            ("Tino", "Livramento", "RB", 23, 0.82, 1.73, 2),
            ("Sandro", "Tonali", "CM", 26, 0.86, 1.81, 1),
            ("Joelinton", "Cassio", "CM", 29, 0.83, 1.86, 3),
            ("Lewis", "Miley", "CM", 20, 0.79, 1.89, 1),
            ("Harvey", "Barnes", "LM", 28, 0.82, 1.74, 1),
            ("Alexander", "Isak", "CF", 26, 0.88, 1.92, 3),
            ("Jacob", "Murphy", "RM", 31, 0.79, 1.73, 2),
            ("Odysseas", "Vlachodimos", "GK", 32, 0.77, 1.91, 2),
            ("Fabian", "Schar", "CB", 34, 0.80, 1.86, 1),
            ("Kieran", "Trippier", "RB", 35, 0.80, 1.73, 1),
            ("Joe", "Willock", "CM", 26, 0.79, 1.86, 3),
            ("Sean", "Longstaff", "CM", 28, 0.77, 1.87, 1),
            ("Miguel", "Almiron", "RM", 32, 0.78, 1.74, 2),
            ("William", "Osula", "CF", 22, 0.75, 1.88, 3),
        ],
    },
    {
        "id": 25, "league_id": 1, "folder": "premierleague", "slug": "astonvilla",
        "name": "Aston Villa", "short": "AVL",
        "c1": (122, 20, 56), "c2": (130, 186, 232), "pattern": "solid", "shorts": (244, 246, 250), "socks": (130, 186, 232),
        "ac1": (244, 246, 250), "ac2": (122, 20, 56), "formation": FORM_4231,
        "squad": [
            ("Emiliano", "Martinez", "GK", 33, 0.87, 1.95, 2),
            ("Ian", "Maatsen", "LB", 24, 0.81, 1.72, 3),
            ("Pau", "Torres", "CB", 29, 0.83, 1.91, 1),
            ("Ezri", "Konsa", "CB", 28, 0.83, 1.83, 3),
            ("Matty", "Cash", "RB", 28, 0.80, 1.85, 1),
            ("Amadou", "Onana", "CM", 24, 0.83, 1.95, 4),
            ("Youri", "Tielemans", "CM", 29, 0.84, 1.76, 3),
            ("Morgan", "Rogers", "LM", 23, 0.83, 1.88, 2),
            ("Marco", "Asensio", "AM", 30, 0.82, 1.82, 2),
            ("Leon", "Bailey", "RM", 28, 0.82, 1.78, 4),
            ("Ollie", "Watkins", "CF", 30, 0.85, 1.80, 3),
            ("Robin", "Olsen", "GK", 36, 0.75, 1.96, 1),
            ("Tyrone", "Mings", "CB", 33, 0.78, 1.96, 3),
            ("Lucas", "Digne", "LB", 32, 0.79, 1.78, 1),
            ("Boubacar", "Kamara", "CM", 26, 0.83, 1.84, 3),
            ("John", "McGinn", "CM", 31, 0.81, 1.78, 1),
            ("Donyell", "Malen", "RM", 27, 0.82, 1.79, 3),
            ("Jhon", "Duran", "CF", 22, 0.81, 1.85, 4),
        ],
    },

    # --- La Liga extras (league_id=4) ---
    {
        "id": 26, "league_id": 4, "folder": "primeradivision", "slug": "athleticclub",
        "name": "Athletic Club", "short": "ATH",
        "c1": (212, 24, 34), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (24, 114, 186), "ac2": (244, 246, 250), "formation": FORM_4231,
        "squad": [
            ("Unai", "Simon", "GK", 29, 0.85, 1.90, 1),
            ("Yuri", "Berchiche", "LB", 36, 0.79, 1.81, 1),
            ("Daniel", "Vivian", "CB", 26, 0.83, 1.84, 1),
            ("Aitor", "Paredes", "CB", 26, 0.80, 1.86, 1),
            ("Andoni", "Gorosabel", "RB", 29, 0.78, 1.74, 1),
            ("Inigo", "Ruiz de Galarreta", "CM", 32, 0.81, 1.75, 1),
            ("Mikel", "Jauregizar", "CM", 22, 0.80, 1.77, 1),
            ("Nico", "Williams", "LM", 23, 0.86, 1.81, 4),
            ("Oihan", "Sancet", "AM", 26, 0.84, 1.88, 1),
            ("Inaki", "Williams", "RM", 32, 0.83, 1.86, 4),
            ("Gorka", "Guruzeta", "CF", 29, 0.80, 1.88, 1),
            ("Julen", "Agirrezabala", "GK", 25, 0.79, 1.87, 1),
            ("Yeray", "Alvarez", "CB", 31, 0.79, 1.82, 1),
            ("Oscar", "de Marcos", "RB", 37, 0.77, 1.82, 1),
            ("Benat", "Prados", "CM", 25, 0.78, 1.80, 1),
            ("Alex", "Berenguer", "LM", 30, 0.80, 1.75, 1),
            ("Unai", "Gomez", "AM", 23, 0.77, 1.83, 1),
            ("Alvaro", "Djalo", "CF", 26, 0.77, 1.78, 4),
        ],
    },
    {
        "id": 27, "league_id": 4, "folder": "primeradivision", "slug": "realsociedad",
        "name": "Real Sociedad", "short": "RSO",
        "c1": (16, 98, 196), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (244, 246, 250), "socks": (16, 98, 196),
        "ac1": (26, 30, 38), "ac2": (212, 174, 52), "formation": FORM_433,
        "squad": [
            ("Alex", "Remiro", "GK", 31, 0.84, 1.91, 1),
            ("Aihen", "Munoz", "LB", 28, 0.78, 1.75, 1),
            ("Nayef", "Aguerd", "CB", 30, 0.82, 1.90, 2),
            ("Igor", "Zubeldia", "CB", 29, 0.81, 1.85, 1),
            ("Jon", "Aramburu", "RB", 23, 0.79, 1.74, 2),
            ("Luka", "Sucic", "CM", 23, 0.81, 1.85, 1),
            ("Brais", "Mendez", "CM", 29, 0.82, 1.84, 1),
            ("Pablo", "Marin", "CM", 22, 0.77, 1.78, 1),
            ("Sergio", "Gomez", "LM", 25, 0.80, 1.71, 2),
            ("Mikel", "Oyarzabal", "CF", 29, 0.84, 1.81, 1),
            ("Takefusa", "Kubo", "RM", 25, 0.84, 1.73, 2),
            ("Unai", "Marrero", "GK", 24, 0.73, 1.89, 1),
            ("Aritz", "Elustondo", "CB", 32, 0.78, 1.80, 1),
            ("Javi", "Lopez", "LB", 24, 0.77, 1.83, 2),
            ("Benat", "Turrientes", "CM", 24, 0.78, 1.79, 1),
            ("Ander", "Barrenetxea", "LM", 24, 0.79, 1.78, 1),
            ("Sheraldo", "Becker", "RM", 31, 0.77, 1.80, 4),
            ("Orri", "Oskarsson", "CF", 21, 0.78, 1.86, 1),
        ],
    },
    {
        "id": 28, "league_id": 4, "folder": "primeradivision", "slug": "villarreal",
        "name": "Villarreal CF", "short": "VIL",
        "c1": (248, 212, 24), "c2": (18, 52, 128), "pattern": "solid", "shorts": (248, 212, 24), "socks": (248, 212, 24),
        "ac1": (128, 22, 54), "ac2": (248, 212, 24), "formation": FORM_4231,
        "squad": [
            ("Luiz", "Junior", "GK", 25, 0.79, 1.92, 3),
            ("Sergi", "Cardona", "LB", 26, 0.79, 1.86, 1),
            ("Logan", "Costa", "CB", 25, 0.79, 1.90, 3),
            ("Juan", "Foyth", "CB", 28, 0.81, 1.87, 1),
            ("Kiko", "Femenia", "RB", 35, 0.77, 1.76, 1),
            ("Daniel", "Parejo", "CM", 37, 0.81, 1.82, 1),
            ("Santi", "Comesana", "CM", 29, 0.80, 1.88, 1),
            ("Alex", "Baena", "LM", 24, 0.85, 1.74, 2),
            ("Gerard", "Moreno", "AM", 34, 0.83, 1.80, 1),
            ("Yeremy", "Pino", "RM", 23, 0.81, 1.72, 2),
            ("Ayoze", "Perez", "CF", 32, 0.82, 1.78, 2),
            ("Diego", "Conde", "GK", 27, 0.77, 1.88, 1),
            ("Raul", "Albiol", "CB", 40, 0.76, 1.90, 1),
            ("Pape", "Gueye", "CM", 27, 0.79, 1.89, 4),
            ("Denis", "Suarez", "CM", 32, 0.77, 1.76, 1),
            ("Ilias", "Akhomach", "RM", 22, 0.78, 1.75, 2),
            ("Nicolas", "Pepe", "RM", 31, 0.79, 1.83, 4),
            ("Thierno", "Barry", "CF", 23, 0.80, 1.95, 4),
        ],
    },

    # --- Serie A extras (league_id=6) ---
    {
        "id": 29, "league_id": 6, "folder": "seriea", "slug": "asroma",
        "name": "AS Roma", "short": "ROM",
        "c1": (138, 22, 34), "c2": (244, 178, 28), "pattern": "solid", "shorts": (138, 22, 34), "socks": (138, 22, 34),
        "ac1": (244, 246, 250), "ac2": (138, 22, 34), "formation": FORM_4231,
        "squad": [
            ("Mile", "Svilar", "GK", 26, 0.84, 1.89, 1),
            ("Angelino", "Tasende", "LB", 29, 0.81, 1.71, 1),
            ("Evan", "Ndicka", "CB", 26, 0.82, 1.92, 4),
            ("Gianluca", "Mancini", "CB", 30, 0.82, 1.90, 1),
            ("Zeki", "Celik", "RB", 29, 0.78, 1.80, 2),
            ("Manu", "Kone", "CM", 25, 0.83, 1.85, 4),
            ("Bryan", "Cristante", "CM", 31, 0.80, 1.86, 1),
            ("Stephan", "El Shaarawy", "LM", 33, 0.79, 1.78, 2),
            ("Paulo", "Dybala", "AM", 32, 0.86, 1.77, 1),
            ("Matias", "Soule", "RM", 23, 0.81, 1.82, 2),
            ("Artem", "Dovbyk", "CF", 29, 0.84, 1.89, 1),
            ("Pierluigi", "Gollini", "GK", 31, 0.76, 1.94, 1),
            ("Mats", "Hummels", "CB", 37, 0.80, 1.91, 1),
            ("Devyne", "Rensch", "RB", 23, 0.78, 1.79, 3),
            ("Niccolo", "Pisilli", "CM", 21, 0.78, 1.82, 1),
            ("Lorenzo", "Pellegrini", "AM", 30, 0.81, 1.86, 1),
            ("Tommaso", "Baldanzi", "AM", 23, 0.78, 1.70, 1),
            ("Eldor", "Shomurodov", "CF", 30, 0.76, 1.90, 2),
        ],
    },
    {
        "id": 30, "league_id": 6, "folder": "seriea", "slug": "atalanta",
        "name": "Atalanta BC", "short": "ATA",
        "c1": (16, 72, 168), "c2": (20, 22, 26), "pattern": "stripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (244, 246, 250), "ac2": (16, 72, 168), "formation": FORM_4231,
        "squad": [
            ("Marco", "Carnesecchi", "GK", 25, 0.83, 1.91, 1),
            ("Matteo", "Ruggeri", "LB", 23, 0.80, 1.87, 1),
            ("Giorgio", "Scalvini", "CB", 22, 0.82, 1.94, 1),
            ("Isak", "Hien", "CB", 27, 0.81, 1.91, 3),
            ("Raoul", "Bellanova", "RB", 26, 0.81, 1.88, 1),
            ("Ederson", "Silva", "CM", 26, 0.85, 1.83, 3),
            ("Marten", "de Roon", "CM", 35, 0.81, 1.85, 1),
            ("Ademola", "Lookman", "LM", 28, 0.86, 1.74, 4),
            ("Charles", "De Ketelaere", "AM", 25, 0.83, 1.92, 1),
            ("Lazar", "Samardzic", "RM", 24, 0.80, 1.84, 1),
            ("Mateo", "Retegui", "CF", 27, 0.84, 1.86, 2),
            ("Rui", "Patricio", "GK", 38, 0.76, 1.90, 1),
            ("Berat", "Djimsiti", "CB", 33, 0.80, 1.90, 1),
            ("Davide", "Zappacosta", "RB", 34, 0.79, 1.82, 1),
            ("Mario", "Pasalic", "CM", 31, 0.80, 1.88, 1),
            ("Marco", "Brescianini", "CM", 26, 0.77, 1.88, 1),
            ("Nicolo", "Zaniolo", "AM", 26, 0.78, 1.90, 1),
            ("Gianluca", "Scamacca", "CF", 27, 0.82, 1.95, 1),
        ],
    },

    # --- Bundesliga extras (league_id=2) ---
    {
        "id": 31, "league_id": 2, "folder": "1bundesliga", "slug": "rbleipzig",
        "name": "RB Leipzig", "short": "RBL",
        "c1": (244, 246, 250), "c2": (212, 22, 46), "pattern": "side_panels", "shorts": (212, 22, 46), "socks": (244, 246, 250),
        "ac1": (16, 36, 86), "ac2": (212, 22, 46), "formation": FORM_4231,
        "squad": [
            ("Peter", "Gulacsi", "GK", 36, 0.82, 1.91, 1),
            ("David", "Raum", "LB", 28, 0.82, 1.80, 1),
            ("Castello", "Lukeba", "CB", 23, 0.83, 1.84, 4),
            ("Willi", "Orban", "CB", 33, 0.82, 1.86, 1),
            ("Lutsharel", "Geertruida", "RB", 25, 0.82, 1.85, 4),
            ("Amadou", "Haidara", "CM", 28, 0.80, 1.74, 4),
            ("Nicolas", "Seiwald", "CM", 25, 0.80, 1.79, 1),
            ("Antonio", "Nusa", "LM", 21, 0.80, 1.80, 3),
            ("Xavi", "Simons", "AM", 23, 0.86, 1.79, 3),
            ("Christoph", "Baumgartner", "RM", 26, 0.80, 1.80, 1),
            ("Benjamin", "Sesko", "CF", 23, 0.85, 1.95, 1),
            ("Maarten", "Vandevoordt", "GK", 24, 0.78, 1.92, 1),
            ("Lukas", "Klostermann", "CB", 30, 0.79, 1.89, 1),
            ("Benjamin", "Henrichs", "RB", 29, 0.80, 1.83, 3),
            ("Arthur", "Vermeeren", "CM", 21, 0.79, 1.80, 1),
            ("Xaver", "Schlager", "CM", 28, 0.81, 1.74, 1),
            ("Yussuf", "Poulsen", "CF", 32, 0.76, 1.92, 3),
            ("Lois", "Openda", "CF", 26, 0.85, 1.77, 4),
        ],
    },
    {
        "id": 32, "league_id": 2, "folder": "1bundesliga", "slug": "frankfurt",
        "name": "Eintracht Frankfurt", "short": "SGE",
        "c1": (20, 22, 26), "c2": (212, 24, 34), "pattern": "pinstripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (244, 246, 250), "ac2": (212, 24, 34), "formation": FORM_4231,
        "squad": [
            ("Kevin", "Trapp", "GK", 35, 0.81, 1.89, 1),
            ("Nathaniel", "Brown", "LB", 23, 0.79, 1.76, 3),
            ("Arthur", "Theate", "CB", 26, 0.81, 1.85, 1),
            ("Robin", "Koch", "CB", 29, 0.82, 1.92, 1),
            ("Rasmus", "Kristensen", "RB", 28, 0.79, 1.87, 1),
            ("Hugo", "Larsson", "CM", 22, 0.81, 1.87, 1),
            ("Ellyes", "Skhiri", "CM", 31, 0.80, 1.85, 2),
            ("Ansgar", "Knauff", "LM", 24, 0.78, 1.80, 3),
            ("Mario", "Gotze", "AM", 34, 0.80, 1.76, 1),
            ("Can", "Uzun", "RM", 20, 0.79, 1.86, 2),
            ("Hugo", "Ekitike", "CF", 24, 0.84, 1.89, 3),
            ("Kaua", "Santos", "GK", 23, 0.76, 1.96, 3),
            ("Tuta", "Lucas", "CB", 27, 0.79, 1.84, 3),
            ("Timothy", "Chandler", "RB", 36, 0.73, 1.86, 3),
            ("Fares", "Chaibi", "AM", 23, 0.78, 1.83, 2),
            ("Jean-Matteo", "Bahoya", "LM", 21, 0.76, 1.80, 4),
            ("Elye", "Wahi", "CF", 23, 0.79, 1.84, 4),
            ("Igor", "Matanovic", "CF", 23, 0.75, 1.94, 1),
        ],
    },

    # --- Ligue 1 extras (league_id=7) ---
    {
        "id": 33, "league_id": 7, "folder": "ligue1", "slug": "marseille",
        "name": "Olympique de Marseille", "short": "OM",
        "c1": (244, 246, 250), "c2": (42, 168, 228), "pattern": "solid", "shorts": (244, 246, 250), "socks": (244, 246, 250),
        "ac1": (16, 46, 86), "ac2": (42, 168, 228), "formation": FORM_433,
        "squad": [
            ("Geronimo", "Rulli", "GK", 34, 0.82, 1.89, 2),
            ("Quentin", "Merlin", "LB", 24, 0.78, 1.73, 1),
            ("Leonardo", "Balerdi", "CB", 27, 0.82, 1.87, 1),
            ("Lilian", "Brassier", "CB", 26, 0.78, 1.86, 4),
            ("Michael", "Murillo", "RB", 30, 0.78, 1.84, 4),
            ("Pierre-Emile", "Hojbjerg", "CM", 30, 0.83, 1.85, 1),
            ("Adrien", "Rabiot", "CM", 31, 0.84, 1.88, 1),
            ("Valentin", "Rongier", "CM", 31, 0.79, 1.72, 1),
            ("Luis", "Henrique", "LM", 24, 0.80, 1.81, 3),
            ("Amine", "Gouiri", "CF", 26, 0.81, 1.81, 2),
            ("Mason", "Greenwood", "RM", 24, 0.83, 1.81, 3),
            ("Jeffrey", "de Lange", "GK", 28, 0.74, 1.90, 1),
            ("Derek", "Cornelius", "CB", 28, 0.76, 1.87, 4),
            ("Ulisses", "Garcia", "LB", 30, 0.75, 1.85, 2),
            ("Ismael", "Bennacer", "CM", 28, 0.82, 1.75, 2),
            ("Amine", "Harit", "AM", 29, 0.79, 1.79, 2),
            ("Jonathan", "Rowe", "LM", 23, 0.77, 1.73, 3),
            ("Neal", "Maupay", "CF", 29, 0.77, 1.73, 1),
        ],
    },
    {
        "id": 34, "league_id": 7, "folder": "ligue1", "slug": "monaco",
        "name": "AS Monaco", "short": "ASM",
        "c1": (218, 22, 34), "c2": (244, 246, 250), "pattern": "sash", "shorts": (244, 246, 250), "socks": (244, 246, 250),
        "ac1": (20, 32, 62), "ac2": (218, 182, 62), "formation": FORM_4231,
        "squad": [
            ("Radoslaw", "Majecki", "GK", 26, 0.79, 1.93, 1),
            ("Caio", "Henrique", "LB", 28, 0.80, 1.78, 2),
            ("Thilo", "Kehrer", "CB", 29, 0.80, 1.86, 3),
            ("Wilfried", "Singo", "CB", 25, 0.81, 1.90, 4),
            ("Vanderson", "Campos", "RB", 25, 0.81, 1.80, 3),
            ("Denis", "Zakaria", "CM", 29, 0.82, 1.91, 4),
            ("Lamine", "Camara", "CM", 22, 0.80, 1.73, 4),
            ("Eliesse", "Ben Seghir", "LM", 21, 0.81, 1.78, 2),
            ("Aleksandr", "Golovin", "AM", 30, 0.82, 1.80, 1),
            ("Maghnes", "Akliouche", "RM", 24, 0.82, 1.83, 2),
            ("Breel", "Embolo", "CF", 29, 0.81, 1.87, 4),
            ("Philipp", "Kohn", "GK", 28, 0.77, 1.90, 1),
            ("Mohammed", "Salisu", "CB", 27, 0.78, 1.91, 4),
            ("Christian", "Mawissa", "LB", 21, 0.76, 1.85, 4),
            ("Soungoutou", "Magassa", "CM", 22, 0.76, 1.88, 4),
            ("Takumi", "Minamino", "AM", 31, 0.80, 1.74, 2),
            ("George", "Ilenikhena", "CF", 19, 0.77, 1.85, 4),
            ("Folarin", "Balogun", "CF", 24, 0.80, 1.78, 4),
        ],
    },
    {
        "id": 35, "league_id": 7, "folder": "ligue1", "slug": "lyon",
        "name": "Olympique Lyonnais", "short": "OL",
        "c1": (244, 246, 250), "c2": (20, 64, 158), "pattern": "chest_band", "shorts": (244, 246, 250), "socks": (244, 246, 250),
        "ac1": (24, 28, 38), "ac2": (212, 24, 44), "formation": FORM_433,
        "squad": [
            ("Lucas", "Perri", "GK", 28, 0.81, 1.97, 2),
            ("Nicolas", "Tagliafico", "LB", 33, 0.80, 1.72, 2),
            ("Moussa", "Niakhate", "CB", 30, 0.79, 1.90, 4),
            ("Duje", "Caleta-Car", "CB", 29, 0.78, 1.92, 1),
            ("Ainsley", "Maitland-Niles", "RB", 28, 0.78, 1.80, 3),
            ("Nemanja", "Matic", "CM", 37, 0.78, 1.94, 1),
            ("Corentin", "Tolisso", "CM", 31, 0.81, 1.81, 3),
            ("Tanner", "Tessmann", "CM", 24, 0.77, 1.88, 1),
            ("Malick", "Fofana", "LM", 21, 0.81, 1.69, 4),
            ("Alexandre", "Lacazette", "CF", 35, 0.81, 1.75, 4),
            ("Rayan", "Cherki", "RM", 22, 0.83, 1.77, 2),
            ("Remy", "Descamps", "GK", 30, 0.73, 1.96, 1),
            ("Clinton", "Mata", "RB", 33, 0.78, 1.80, 4),
            ("Abner", "Vinicius", "LB", 26, 0.75, 1.81, 3),
            ("Jordan", "Veretout", "CM", 33, 0.78, 1.77, 1),
            ("Thiago", "Almada", "AM", 25, 0.81, 1.71, 2),
            ("Ernest", "Nuamah", "RM", 22, 0.77, 1.78, 4),
            ("Georges", "Mikautadze", "CF", 25, 0.80, 1.76, 1),
        ],
    },

    # --- Trendyol Süper Lig extras (league_id=5) ---
    {
        "id": 36, "league_id": 5, "folder": "superlig", "slug": "basaksehir",
        "name": "İstanbul Başakşehir", "short": "IBFK",
        "c1": (236, 98, 22), "c2": (18, 44, 96), "pattern": "solid", "shorts": (18, 44, 96), "socks": (236, 98, 22),
        "ac1": (244, 246, 250), "ac2": (236, 98, 22), "formation": FORM_433,
        "squad": [
            ("Muhammed", "Sengezer", "GK", 29, 0.77, 1.92, 1),
            ("Lucas", "Lima", "LB", 34, 0.75, 1.77, 3),
            ("Jerome", "Opoku", "CB", 27, 0.77, 1.97, 4),
            ("Leo", "Duarte", "CB", 29, 0.77, 1.83, 3),
            ("Onur", "Bulut", "RB", 32, 0.75, 1.79, 2),
            ("Berat", "Ozdemir", "CM", 28, 0.76, 1.87, 1),
            ("Olivier", "Kemen", "CM", 29, 0.76, 1.77, 4),
            ("Miguel", "Crespo", "CM", 29, 0.77, 1.86, 1),
            ("Ivan", "Brnic", "LM", 24, 0.74, 1.81, 1),
            ("Krzysztof", "Piatek", "CF", 31, 0.80, 1.83, 1),
            ("Deniz", "Turuc", "RM", 33, 0.76, 1.75, 2),
            ("Volkan", "Babacan", "GK", 37, 0.73, 1.92, 1),
            ("Hamza", "Gureler", "CB", 20, 0.72, 1.88, 1),
            ("Festy", "Ebosele", "RB", 23, 0.75, 1.80, 4),
            ("Umut", "Gunes", "CM", 26, 0.74, 1.81, 1),
            ("Yusuf", "Sari", "RM", 27, 0.77, 1.68, 2),
            ("Philippe", "Keny", "CF", 27, 0.74, 1.88, 4),
            ("Eldor", "Uzbek", "CF", 25, 0.73, 1.84, 2),
        ],
    },
    {
        "id": 37, "league_id": 5, "folder": "superlig", "slug": "samsunspor",
        "name": "Samsunspor", "short": "SAM",
        "c1": (204, 18, 32), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (244, 246, 250), "socks": (204, 18, 32),
        "ac1": (20, 22, 26), "ac2": (204, 18, 32), "formation": FORM_4231,
        "squad": [
            ("Okan", "Kocuk", "GK", 30, 0.77, 1.87, 1),
            ("Marc", "Bola", "LB", 28, 0.75, 1.83, 4),
            ("Rick", "van Drongelen", "CB", 27, 0.77, 1.88, 1),
            ("Lubomir", "Satka", "CB", 30, 0.76, 1.88, 1),
            ("Zeki", "Yavru", "RB", 34, 0.74, 1.76, 1),
            ("Celil", "Yuksel", "CM", 28, 0.74, 1.73, 1),
            ("Youssef", "Ait Bennasser", "CM", 29, 0.76, 1.84, 2),
            ("Arbnor", "Muja", "LM", 27, 0.75, 1.80, 1),
            ("Carlo", "Holse", "AM", 27, 0.78, 1.76, 1),
            ("Emre", "Kilinc", "RM", 31, 0.76, 1.74, 1),
            ("Marius", "Mouandilmadji", "CF", 28, 0.77, 1.90, 4),
            ("Halil", "Yeral", "GK", 26, 0.71, 1.89, 1),
            ("Yunus Emre", "Cift", "CB", 22, 0.73, 1.87, 1),
            ("Soner", "Gonul", "LB", 29, 0.73, 1.76, 1),
            ("Olivier", "Ntcham", "CM", 30, 0.77, 1.80, 4),
            ("Kingsley", "Schindler", "RM", 33, 0.74, 1.83, 3),
            ("Nany", "Dimata", "CF", 28, 0.76, 1.85, 4),
            ("Ercan", "Kara", "CF", 30, 0.74, 1.92, 2),
        ],
    },

    # --- Eredivisie extra (league_id=3) ---
    {
        "id": 38, "league_id": 3, "folder": "eredivisie", "slug": "feyenoord",
        "name": "Feyenoord", "short": "FEY",
        "c1": (218, 22, 34), "c2": (244, 246, 250), "pattern": "parcali", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (16, 48, 72), "ac2": (132, 224, 146), "formation": FORM_433,
        "squad": [
            ("Timon", "Wellenreuther", "GK", 30, 0.79, 1.87, 1),
            ("Hugo", "Bueno", "LB", 23, 0.79, 1.80, 2),
            ("David", "Hancko", "CB", 28, 0.84, 1.88, 1),
            ("Gernot", "Trauner", "CB", 34, 0.79, 1.84, 1),
            ("Givairo", "Read", "RB", 20, 0.78, 1.78, 3),
            ("Quinten", "Timber", "CM", 25, 0.83, 1.79, 3),
            ("In-Beom", "Hwang", "CM", 29, 0.81, 1.77, 2),
            ("Antoni", "Milambo", "CM", 21, 0.79, 1.79, 4),
            ("Igor", "Paixao", "LM", 26, 0.82, 1.68, 3),
            ("Ayase", "Ueda", "CF", 27, 0.80, 1.82, 2),
            ("Anis", "Hadj Moussa", "RM", 24, 0.79, 1.76, 2),
            ("Justin", "Bijlow", "GK", 28, 0.80, 1.88, 1),
            ("Thomas", "Beelen", "CB", 25, 0.77, 1.92, 1),
            ("Bart", "Nieuwkoop", "RB", 30, 0.76, 1.80, 1),
            ("Jakub", "Moder", "CM", 27, 0.79, 1.91, 1),
            ("Calvin", "Stengs", "AM", 27, 0.80, 1.87, 3),
            ("Luka", "Ivanusec", "LM", 27, 0.78, 1.75, 1),
            ("Julian", "Carranza", "CF", 26, 0.78, 1.82, 2),
        ],
    },

    # --- Liga Portugal (league_id=8) ---
    {
        "id": 39, "league_id": 8, "folder": "ligaportugal", "slug": "benfica",
        "name": "SL Benfica", "short": "SLB",
        "c1": (218, 22, 34), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (218, 22, 34),
        "ac1": (20, 24, 30), "ac2": (218, 22, 34), "formation": FORM_433,
        "squad": [
            ("Anatoliy", "Trubin", "GK", 24, 0.83, 1.99, 1),
            ("Alvaro", "Carreras", "LB", 23, 0.82, 1.86, 1),
            ("Antonio", "Silva", "CB", 22, 0.83, 1.87, 1),
            ("Nicolas", "Otamendi", "CB", 38, 0.81, 1.83, 2),
            ("Alexander", "Bah", "RB", 28, 0.80, 1.83, 3),
            ("Florentino", "Luis", "CM", 26, 0.81, 1.84, 4),
            ("Fredrik", "Aursnes", "CM", 30, 0.82, 1.79, 1),
            ("Orkun", "Kokcu", "CM", 25, 0.83, 1.75, 2),
            ("Kerem", "Akturkoglu", "LM", 27, 0.83, 1.73, 2),
            ("Vangelis", "Pavlidis", "CF", 27, 0.83, 1.86, 1),
            ("Angel", "Di Maria", "RM", 38, 0.83, 1.78, 2),
            ("Samuel", "Soares", "GK", 24, 0.75, 1.90, 1),
            ("Tomas", "Araujo", "CB", 24, 0.81, 1.87, 1),
            ("Jan-Niklas", "Beste", "LB", 27, 0.78, 1.75, 1),
            ("Leandro", "Barreiro", "CM", 26, 0.78, 1.74, 3),
            ("Renato", "Sanches", "CM", 28, 0.78, 1.76, 4),
            ("Andreas", "Schjelderup", "LM", 22, 0.79, 1.76, 1),
            ("Arthur", "Cabral", "CF", 28, 0.79, 1.86, 3),
        ],
    },
    {
        "id": 40, "league_id": 8, "folder": "ligaportugal", "slug": "sporting",
        "name": "Sporting CP", "short": "SCP",
        "c1": (12, 138, 68), "c2": (244, 246, 250), "pattern": "hoops", "shorts": (20, 22, 26), "socks": (12, 138, 68),
        "ac1": (20, 22, 26), "ac2": (12, 138, 68), "formation": FORM_433,
        "squad": [
            ("Franco", "Israel", "GK", 26, 0.79, 1.90, 2),
            ("Maxi", "Araujo", "LB", 26, 0.80, 1.79, 2),
            ("Goncalo", "Inacio", "CB", 24, 0.84, 1.86, 1),
            ("Ousmane", "Diomande", "CB", 22, 0.83, 1.90, 4),
            ("Geovany", "Quenda", "RB", 19, 0.81, 1.72, 4),
            ("Morten", "Hjulmand", "CM", 27, 0.84, 1.85, 1),
            ("Hidemasa", "Morita", "CM", 31, 0.81, 1.77, 2),
            ("Daniel", "Braganca", "CM", 27, 0.80, 1.75, 1),
            ("Pedro", "Goncalves", "LM", 28, 0.84, 1.73, 1),
            ("Conrad", "Harder", "CF", 21, 0.79, 1.85, 1),
            ("Francisco", "Trincao", "RM", 26, 0.83, 1.84, 1),
            ("Rui", "Silva", "GK", 32, 0.80, 1.91, 1),
            ("Zeno", "Debast", "CB", 22, 0.80, 1.91, 1),
            ("Eduardo", "Quaresma", "CB", 24, 0.79, 1.84, 1),
            ("Ivan", "Fresneda", "RB", 21, 0.77, 1.83, 1),
            ("Joao", "Simoes", "CM", 19, 0.75, 1.76, 1),
            ("Geny", "Catamo", "RM", 25, 0.79, 1.72, 4),
            ("Marcus", "Edwards", "RM", 27, 0.79, 1.68, 3),
        ],
    },
    {
        "id": 41, "league_id": 8, "folder": "ligaportugal", "slug": "porto",
        "name": "FC Porto", "short": "POR",
        "c1": (16, 78, 178), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (16, 78, 178), "socks": (244, 246, 250),
        "ac1": (236, 118, 28), "ac2": (20, 32, 68), "formation": FORM_4231,
        "squad": [
            ("Diogo", "Costa", "GK", 26, 0.86, 1.86, 1),
            ("Francisco", "Moura", "LB", 26, 0.79, 1.81, 1),
            ("Nehuen", "Perez", "CB", 26, 0.80, 1.85, 2),
            ("Tiago", "Djalo", "CB", 26, 0.79, 1.90, 4),
            ("Martim", "Fernandes", "RB", 20, 0.78, 1.81, 1),
            ("Alan", "Varela", "CM", 25, 0.83, 1.77, 2),
            ("Nico", "Gonzalez", "CM", 24, 0.81, 1.88, 1),
            ("Galeno", "Rodrigues", "LM", 28, 0.82, 1.79, 3),
            ("Rodrigo", "Mora", "AM", 19, 0.81, 1.68, 1),
            ("Pepe", "Aquino", "RM", 29, 0.81, 1.75, 3),
            ("Samu", "Omorodion", "CF", 22, 0.84, 1.93, 4),
            ("Claudio", "Ramos", "GK", 34, 0.76, 1.83, 1),
            ("Otavio", "Ataide", "CB", 24, 0.78, 1.87, 3),
            ("Joao", "Mario", "RB", 26, 0.78, 1.78, 1),
            ("Stephen", "Eustaquio", "CM", 29, 0.79, 1.77, 2),
            ("Fabio", "Vieira", "AM", 26, 0.80, 1.70, 1),
            ("Danny", "Namaso", "CF", 25, 0.76, 1.82, 4),
            ("Deniz", "Gul", "CF", 22, 0.75, 1.90, 2),
        ],
    },

    # --- Saudi Pro League (league_id=9) ---
    {
        "id": 42, "league_id": 9, "folder": "saudipro", "slug": "alhilal",
        "name": "Al-Hilal", "short": "HIL",
        "c1": (14, 76, 186), "c2": (244, 246, 250), "pattern": "solid", "shorts": (14, 76, 186), "socks": (14, 76, 186),
        "ac1": (244, 246, 250), "ac2": (14, 76, 186), "formation": FORM_4231,
        "squad": [
            ("Yassine", "Bounou", "GK", 35, 0.84, 1.95, 2),
            ("Renan", "Lodi", "LB", 28, 0.80, 1.73, 2),
            ("Kalidou", "Koulibaly", "CB", 35, 0.83, 1.86, 4),
            ("Ali", "Al-Bulayhi", "CB", 36, 0.77, 1.82, 2),
            ("Joao", "Cancelo", "RB", 32, 0.84, 1.82, 2),
            ("Ruben", "Neves", "CM", 29, 0.84, 1.80, 1),
            ("Sergej", "Milinkovic-Savic", "CM", 31, 0.85, 1.91, 1),
            ("Salem", "Al-Dawsari", "LM", 34, 0.81, 1.71, 2),
            ("Marcos", "Leonardo", "AM", 23, 0.82, 1.75, 3),
            ("Malcom", "Filipe", "RM", 29, 0.83, 1.72, 3),
            ("Aleksandar", "Mitrovic", "CF", 31, 0.85, 1.89, 1),
            ("Mohammed", "Al-Owais", "GK", 34, 0.74, 1.85, 2),
            ("Hassan", "Tambakti", "CB", 27, 0.77, 1.83, 2),
            ("Yasser", "Al-Shahrani", "LB", 34, 0.75, 1.71, 2),
            ("Mohamed", "Kanno", "CM", 31, 0.78, 1.92, 2),
            ("Kaio", "Cesar", "RM", 22, 0.77, 1.70, 3),
            ("Nasser", "Al-Dawsari", "CM", 27, 0.76, 1.78, 2),
            ("Abdullah", "Al-Hamdan", "CF", 26, 0.74, 1.84, 2),
        ],
    },
    {
        "id": 43, "league_id": 9, "folder": "saudipro", "slug": "alnassr",
        "name": "Al-Nassr", "short": "NSR",
        "c1": (246, 206, 22), "c2": (18, 62, 152), "pattern": "solid", "shorts": (18, 62, 152), "socks": (246, 206, 22),
        "ac1": (18, 34, 78), "ac2": (246, 206, 22), "formation": FORM_4231,
        "squad": [
            ("Bento", "Krepski", "GK", 27, 0.81, 1.90, 2),
            ("Nawaf", "Boushal", "LB", 26, 0.75, 1.76, 2),
            ("Mohamed", "Simakan", "CB", 26, 0.82, 1.87, 4),
            ("Aymeric", "Laporte", "CB", 32, 0.84, 1.91, 1),
            ("Sultan", "Al-Ghannam", "RB", 32, 0.78, 1.73, 2),
            ("Marcelo", "Brozovic", "CM", 33, 0.82, 1.81, 1),
            ("Otavio", "Monteiro", "CM", 31, 0.82, 1.71, 2),
            ("Sadio", "Mane", "LM", 34, 0.83, 1.74, 4),
            ("Anderson", "Talisca", "AM", 32, 0.82, 1.90, 3),
            ("Angelo", "Gabriel", "RM", 21, 0.78, 1.73, 3),
            ("Cristiano", "Ronaldo", "CF", 41, 0.86, 1.87, 2),
            ("Raghed", "Najjar", "GK", 29, 0.72, 1.86, 2),
            ("Ali", "Lajami", "CB", 30, 0.76, 1.80, 2),
            ("Abdulrahman", "Ghareeb", "LM", 29, 0.76, 1.65, 2),
            ("Abdullah", "Al-Khaibari", "CM", 29, 0.76, 1.76, 2),
            ("Wesley", "Gassova", "RM", 21, 0.76, 1.80, 3),
            ("Mohammed", "Maran", "CF", 25, 0.73, 1.82, 2),
            ("Jhon", "Duran", "CF", 22, 0.82, 1.85, 4),
        ],
    },
    {
        "id": 44, "league_id": 9, "folder": "saudipro", "slug": "alittihad",
        "name": "Al-Ittihad", "short": "ITT",
        "c1": (244, 198, 22), "c2": (20, 22, 26), "pattern": "stripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (244, 246, 250), "ac2": (20, 22, 26), "formation": FORM_4231,
        "squad": [
            ("Predrag", "Rajkovic", "GK", 30, 0.81, 1.92, 1),
            ("Mario", "Mitaj", "LB", 22, 0.77, 1.80, 1),
            ("Danilo", "Pereira", "CB", 34, 0.80, 1.88, 4),
            ("Saad", "Al-Mousa", "CB", 23, 0.75, 1.84, 2),
            ("Muhannad", "Shanqeeti", "RB", 27, 0.76, 1.75, 2),
            ("N'Golo", "Kante", "CM", 35, 0.84, 1.68, 4),
            ("Fabinho", "Tavares", "CM", 32, 0.82, 1.88, 3),
            ("Steven", "Bergwijn", "LM", 28, 0.81, 1.78, 3),
            ("Houssem", "Aouar", "AM", 28, 0.81, 1.75, 2),
            ("Moussa", "Diaby", "RM", 27, 0.83, 1.70, 4),
            ("Karim", "Benzema", "CF", 38, 0.86, 1.85, 2),
            ("Mohammed", "Al-Mahasneh", "GK", 28, 0.71, 1.87, 2),
            ("Hassan", "Kadesh", "CB", 33, 0.75, 1.79, 2),
            ("Fawaz", "Al-Sqoor", "RB", 30, 0.74, 1.75, 2),
            ("Unai", "Hernandez", "CM", 21, 0.75, 1.72, 1),
            ("Abdulaziz", "Al-Bishi", "RM", 32, 0.74, 1.72, 2),
            ("Saleh", "Al-Shehri", "CF", 32, 0.75, 1.84, 2),
            ("Talal", "Haji", "CF", 18, 0.71, 1.82, 2),
        ],
    },
    {
        "id": 45, "league_id": 9, "folder": "saudipro", "slug": "alahli",
        "name": "Al-Ahli", "short": "AHL",
        "c1": (16, 146, 82), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (16, 146, 82),
        "ac1": (244, 246, 250), "ac2": (16, 146, 82), "formation": FORM_4231,
        "squad": [
            ("Edouard", "Mendy", "GK", 34, 0.82, 1.94, 4),
            ("Saad", "Balobaid", "LB", 26, 0.74, 1.74, 2),
            ("Roger", "Ibanez", "CB", 27, 0.82, 1.85, 3),
            ("Merih", "Demiral", "CB", 28, 0.82, 1.90, 2),
            ("Ali", "Majrashi", "RB", 26, 0.76, 1.73, 2),
            ("Franck", "Kessie", "CM", 29, 0.83, 1.83, 4),
            ("Gabri", "Veiga", "CM", 24, 0.80, 1.84, 1),
            ("Galeno", "Wenderson", "LM", 28, 0.82, 1.79, 3),
            ("Roberto", "Firmino", "AM", 34, 0.80, 1.81, 3),
            ("Riyad", "Mahrez", "RM", 35, 0.83, 1.79, 2),
            ("Ivan", "Toney", "CF", 30, 0.83, 1.85, 3),
            ("Abdulrahman", "Al-Sanbi", "GK", 25, 0.71, 1.87, 2),
            ("Rayan", "Hamed", "CB", 24, 0.73, 1.84, 2),
            ("Ziyad", "Al-Johani", "CM", 24, 0.74, 1.80, 2),
            ("Alexsander", "Gomes", "CM", 22, 0.77, 1.77, 3),
            ("Firas", "Al-Buraikan", "CF", 26, 0.78, 1.81, 2),
            ("Sumayhan", "Al-Nabit", "LM", 30, 0.73, 1.71, 2),
            ("Fahad", "Al-Rashidi", "RM", 29, 0.72, 1.74, 2),
        ],
    },

    # --- MLS (league_id=10) ---
    {
        "id": 46, "league_id": 10, "folder": "mls", "slug": "intermiami",
        "name": "Inter Miami CF", "short": "MIA",
        "c1": (244, 168, 192), "c2": (20, 22, 26), "pattern": "solid", "shorts": (20, 22, 26), "socks": (244, 168, 192),
        "ac1": (20, 22, 26), "ac2": (244, 168, 192), "formation": FORM_433,
        "squad": [
            ("Oscar", "Ustari", "GK", 40, 0.76, 1.84, 2),
            ("Jordi", "Alba", "LB", 37, 0.81, 1.70, 1),
            ("Noah", "Allen", "CB", 22, 0.75, 1.78, 1),
            ("Maximiliano", "Falcon", "CB", 29, 0.78, 1.80, 2),
            ("Marcelo", "Weigandt", "RB", 26, 0.76, 1.78, 2),
            ("Sergio", "Busquets", "CM", 37, 0.82, 1.89, 1),
            ("Federico", "Redondo", "CM", 23, 0.79, 1.88, 2),
            ("Telasco", "Segovia", "CM", 23, 0.77, 1.78, 2),
            ("Tadeo", "Allende", "LM", 27, 0.77, 1.84, 2),
            ("Luis", "Suarez", "CF", 39, 0.82, 1.82, 2),
            ("Lionel", "Messi", "RM", 39, 0.88, 1.70, 1),
            ("Drake", "Callender", "GK", 28, 0.77, 1.91, 1),
            ("Tomas", "Aviles", "CB", 22, 0.76, 1.86, 2),
            ("Gonzalo", "Lujan", "CB", 25, 0.75, 1.82, 2),
            ("Benjamin", "Cremaschi", "CM", 21, 0.77, 1.80, 1),
            ("Yannick", "Bright", "CM", 24, 0.75, 1.84, 2),
            ("Robert", "Taylor", "LM", 31, 0.75, 1.82, 1),
            ("Fafa", "Picault", "RM", 35, 0.75, 1.73, 4),
        ],
    },
    {
        "id": 47, "league_id": 10, "folder": "mls", "slug": "lafc",
        "name": "Los Angeles FC", "short": "LAFC",
        "c1": (20, 22, 26), "c2": (198, 162, 82), "pattern": "pinstripes", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (236, 230, 212), "ac2": (198, 162, 82), "formation": FORM_433,
        "squad": [
            ("Hugo", "Lloris", "GK", 39, 0.79, 1.88, 1),
            ("Ryan", "Hollingshead", "LB", 35, 0.76, 1.85, 1),
            ("Aaron", "Long", "CB", 33, 0.76, 1.86, 1),
            ("Eddie", "Segura", "CB", 29, 0.76, 1.82, 4),
            ("Sergi", "Palencia", "RB", 30, 0.77, 1.70, 1),
            ("Timothy", "Tillman", "CM", 27, 0.77, 1.80, 3),
            ("Igor", "Jesus", "CM", 23, 0.77, 1.79, 3),
            ("Mark", "Delgado", "CM", 31, 0.76, 1.75, 2),
            ("Denis", "Bouanga", "LM", 31, 0.83, 1.80, 4),
            ("Olivier", "Giroud", "CF", 39, 0.79, 1.93, 1),
            ("Cengiz", "Under", "RM", 28, 0.80, 1.73, 2),
            ("David", "Ochoa", "GK", 25, 0.73, 1.88, 2),
            ("Maxime", "Chanot", "CB", 36, 0.74, 1.85, 1),
            ("Artem", "Smolyakov", "LB", 23, 0.74, 1.79, 1),
            ("Odin", "Holm", "CM", 23, 0.75, 1.83, 1),
            ("David", "Martinez", "RM", 20, 0.76, 1.75, 2),
            ("Nathan", "Ordaz", "CF", 22, 0.74, 1.80, 2),
            ("Jeremy", "Ebobisse", "CF", 29, 0.76, 1.83, 4),
        ],
    },
    {
        "id": 48, "league_id": 10, "folder": "mls", "slug": "lagalaxy",
        "name": "LA Galaxy", "short": "LAG",
        "c1": (244, 246, 250), "c2": (16, 48, 122), "pattern": "sash", "shorts": (244, 246, 250), "socks": (244, 246, 250),
        "ac1": (16, 48, 122), "ac2": (244, 204, 34), "formation": FORM_4231,
        "squad": [
            ("John", "McCarthy", "GK", 33, 0.76, 1.91, 1),
            ("John", "Nelson", "LB", 27, 0.74, 1.75, 1),
            ("Maya", "Yoshida", "CB", 37, 0.76, 1.89, 2),
            ("Carlos", "Garces", "CB", 24, 0.76, 1.86, 4),
            ("Miki", "Yamane", "RB", 32, 0.77, 1.78, 2),
            ("Edwin", "Cerrillo", "CM", 25, 0.76, 1.81, 2),
            ("Lucas", "Sanabria", "CM", 22, 0.75, 1.82, 2),
            ("Diego", "Fagundez", "LM", 31, 0.76, 1.73, 2),
            ("Riqui", "Puig", "AM", 26, 0.82, 1.69, 1),
            ("Gabriel", "Pec", "RM", 25, 0.81, 1.73, 2),
            ("Joseph", "Paintsil", "CF", 28, 0.80, 1.68, 4),
            ("Novak", "Micovic", "GK", 24, 0.73, 1.88, 1),
            ("Eriq", "Zavaleta", "CB", 33, 0.73, 1.85, 2),
            ("Julian", "Aude", "LB", 23, 0.75, 1.81, 2),
            ("Marco", "Reus", "AM", 37, 0.80, 1.80, 1),
            ("Isaiah", "Parente", "CM", 26, 0.73, 1.75, 1),
            ("Miguel", "Berry", "CF", 28, 0.73, 1.91, 2),
            ("Christian", "Ramirez", "CF", 35, 0.75, 1.88, 2),
        ],
    },

    # --- Brasileirão Série A (league_id=11) ---
    {
        "id": 49, "league_id": 11, "folder": "brasileirao", "slug": "flamengo",
        "name": "CR Flamengo", "short": "FLA",
        "c1": (204, 18, 28), "c2": (20, 22, 26), "pattern": "hoops", "shorts": (244, 246, 250), "socks": (204, 18, 28),
        "ac1": (244, 246, 250), "ac2": (204, 18, 28), "formation": FORM_4231,
        "squad": [
            ("Agustin", "Rossi", "GK", 30, 0.81, 1.95, 2),
            ("Alex", "Sandro", "LB", 35, 0.79, 1.81, 3),
            ("Leo", "Ortiz", "CB", 30, 0.81, 1.85, 2),
            ("Leo", "Pereira", "CB", 30, 0.80, 1.89, 2),
            ("Wesley", "Franca", "RB", 22, 0.80, 1.73, 3),
            ("Erick", "Pulgar", "CM", 32, 0.80, 1.87, 2),
            ("Gerson", "Santos", "CM", 29, 0.83, 1.84, 4),
            ("Everton", "Cebolinha", "LM", 30, 0.80, 1.74, 3),
            ("Giorgian", "de Arrascaeta", "AM", 32, 0.84, 1.72, 2),
            ("Luiz", "Araujo", "RM", 30, 0.79, 1.75, 3),
            ("Pedro", "Guilherme", "CF", 29, 0.83, 1.86, 2),
            ("Matheus", "Cunha", "GK", 25, 0.75, 1.93, 2),
            ("Danilo", "Silva", "CB", 34, 0.79, 1.84, 3),
            ("Ayrton", "Lucas", "LB", 29, 0.78, 1.81, 3),
            ("Nicolas", "de la Cruz", "CM", 29, 0.81, 1.67, 3),
            ("Allan", "Souza", "CM", 29, 0.77, 1.72, 2),
            ("Bruno", "Henrique", "LM", 35, 0.79, 1.84, 3),
            ("Gonzalo", "Plata", "RM", 25, 0.79, 1.78, 4),
        ],
    },
    {
        "id": 50, "league_id": 11, "folder": "brasileirao", "slug": "palmeiras",
        "name": "SE Palmeiras", "short": "PAL",
        "c1": (0, 108, 58), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (0, 108, 58),
        "ac1": (244, 246, 250), "ac2": (0, 108, 58), "formation": FORM_4231,
        "squad": [
            ("Weverton", "Pereira", "GK", 38, 0.81, 1.89, 3),
            ("Joaquin", "Piquerez", "LB", 27, 0.80, 1.84, 2),
            ("Gustavo", "Gomez", "CB", 33, 0.82, 1.85, 2),
            ("Murilo", "Cerqueira", "CB", 29, 0.80, 1.88, 3),
            ("Marcos", "Rocha", "RB", 37, 0.77, 1.76, 3),
            ("Richard", "Rios", "CM", 26, 0.82, 1.85, 3),
            ("Anibal", "Moreno", "CM", 27, 0.80, 1.77, 2),
            ("Felipe", "Anderson", "LM", 33, 0.81, 1.75, 3),
            ("Raphael", "Veiga", "AM", 31, 0.83, 1.76, 2),
            ("Facundo", "Torres", "RM", 26, 0.80, 1.77, 2),
            ("Vitor", "Roque", "CF", 21, 0.81, 1.74, 3),
            ("Marcelo", "Lomba", "GK", 39, 0.74, 1.88, 3),
            ("Naves", "Kaiky", "CB", 24, 0.76, 1.85, 2),
            ("Mayke", "Rocha", "RB", 33, 0.77, 1.78, 3),
            ("Ze", "Rafael", "CM", 33, 0.78, 1.75, 2),
            ("Mauricio", "Prado", "AM", 25, 0.78, 1.74, 2),
            ("Paulinho", "Henrique", "LM", 25, 0.81, 1.77, 3),
            ("Flaco", "Lopez", "CF", 25, 0.78, 1.88, 2),
        ],
    },
    {
        "id": 51, "league_id": 11, "folder": "brasileirao", "slug": "botafogo",
        "name": "Botafogo FR", "short": "BOT",
        "c1": (20, 22, 26), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (20, 22, 26), "socks": (244, 246, 250),
        "ac1": (244, 246, 250), "ac2": (20, 22, 26), "formation": FORM_4231,
        "squad": [
            ("John", "Victor", "GK", 30, 0.80, 1.97, 2),
            ("Alex", "Telles", "LB", 33, 0.79, 1.81, 2),
            ("Bastos", "Quissanga", "CB", 35, 0.79, 1.80, 4),
            ("Alexander", "Barboza", "CB", 31, 0.79, 1.93, 2),
            ("Vitinho", "Leite", "RB", 26, 0.78, 1.75, 2),
            ("Gregore", "Magalhaes", "CM", 32, 0.78, 1.81, 2),
            ("Marlon", "Freitas", "CM", 31, 0.80, 1.84, 3),
            ("Savarino", "Jefferson", "LM", 29, 0.80, 1.70, 2),
            ("Santiago", "Rodriguez", "AM", 26, 0.79, 1.72, 2),
            ("Artur", "Guimaraes", "RM", 28, 0.79, 1.68, 3),
            ("Igor", "Jesus", "CF", 25, 0.82, 1.79, 3),
            ("Leo", "Linck", "GK", 25, 0.74, 1.94, 1),
            ("Jair", "Cunha", "CB", 21, 0.77, 1.95, 3),
            ("Cuiabano", "Silveira", "LB", 23, 0.76, 1.80, 3),
            ("Danilo", "Barbosa", "CM", 30, 0.76, 1.82, 3),
            ("Patrick", "de Paula", "CM", 26, 0.74, 1.80, 4),
            ("Matheus", "Martins", "LM", 22, 0.76, 1.79, 3),
            ("Mastriani", "Gonzalo", "CF", 33, 0.76, 1.80, 2),
        ],
    },

    # --- Liga Profesional Argentina (league_id=12) ---
    {
        "id": 52, "league_id": 12, "folder": "ligaprofesional", "slug": "bocajuniors",
        "name": "Boca Juniors", "short": "BOC",
        "c1": (12, 54, 134), "c2": (248, 198, 24), "pattern": "chest_band", "shorts": (12, 54, 134), "socks": (12, 54, 134),
        "ac1": (244, 246, 250), "ac2": (12, 54, 134), "formation": FORM_433,
        "squad": [
            ("Agustin", "Marchesin", "GK", 38, 0.79, 1.88, 2),
            ("Marcelo", "Saracchi", "LB", 28, 0.77, 1.72, 2),
            ("Marcos", "Rojo", "CB", 36, 0.79, 1.87, 2),
            ("Ayrton", "Costa", "CB", 26, 0.77, 1.83, 2),
            ("Luis", "Advincula", "RB", 36, 0.78, 1.78, 4),
            ("Ander", "Herrera", "CM", 36, 0.79, 1.82, 1),
            ("Rodrigo", "Battaglia", "CM", 34, 0.78, 1.87, 2),
            ("Kevin", "Zenon", "CM", 24, 0.80, 1.77, 2),
            ("Exequiel", "Zeballos", "LM", 24, 0.79, 1.70, 2),
            ("Edinson", "Cavani", "CF", 39, 0.81, 1.84, 2),
            ("Carlos", "Palacios", "RM", 25, 0.79, 1.80, 2),
            ("Leandro", "Brey", "GK", 23, 0.75, 1.91, 2),
            ("Lautaro", "Di Lollo", "CB", 22, 0.74, 1.88, 2),
            ("Lucas", "Blondel", "RB", 29, 0.75, 1.79, 2),
            ("Tomas", "Belmonte", "CM", 28, 0.76, 1.78, 2),
            ("Alan", "Velasco", "AM", 23, 0.78, 1.67, 2),
            ("Brian", "Aguirre", "LM", 23, 0.76, 1.75, 2),
            ("Miguel", "Merentiel", "CF", 30, 0.80, 1.76, 2),
        ],
    },
    {
        "id": 53, "league_id": 12, "folder": "ligaprofesional", "slug": "riverplate",
        "name": "River Plate", "short": "RIV",
        "c1": (244, 246, 250), "c2": (212, 22, 34), "pattern": "sash", "shorts": (20, 22, 26), "socks": (244, 246, 250),
        "ac1": (212, 22, 34), "ac2": (20, 22, 26), "formation": FORM_433,
        "squad": [
            ("Franco", "Armani", "GK", 39, 0.80, 1.89, 2),
            ("Marcos", "Acuna", "LB", 34, 0.81, 1.72, 2),
            ("Lucas", "Martinez Quarta", "CB", 30, 0.81, 1.83, 2),
            ("German", "Pezzella", "CB", 35, 0.80, 1.87, 2),
            ("Gonzalo", "Montiel", "RB", 29, 0.80, 1.75, 2),
            ("Enzo", "Perez", "CM", 40, 0.77, 1.78, 2),
            ("Giuliano", "Galoppo", "CM", 27, 0.78, 1.80, 2),
            ("Manuel", "Lanzini", "CM", 33, 0.78, 1.67, 2),
            ("Facundo", "Colidio", "LM", 26, 0.79, 1.80, 2),
            ("Sebastian", "Driussi", "CF", 30, 0.80, 1.79, 2),
            ("Franco", "Mastantuono", "RM", 18, 0.81, 1.77, 2),
            ("Jeremias", "Ledesma", "GK", 33, 0.78, 1.86, 2),
            ("Paulo", "Diaz", "CB", 31, 0.79, 1.80, 2),
            ("Fabricio", "Bustos", "RB", 30, 0.77, 1.67, 2),
            ("Rodrigo", "Aliendro", "CM", 35, 0.75, 1.78, 2),
            ("Matias", "Rojas", "AM", 30, 0.77, 1.78, 2),
            ("Pablo", "Solari", "RM", 25, 0.78, 1.81, 2),
            ("Miguel", "Borja", "CF", 33, 0.79, 1.84, 4),
        ],
    },

    # --- Scottish Premiership (league_id=13) ---
    {
        "id": 54, "league_id": 13, "folder": "scottishprem", "slug": "celtic",
        "name": "Celtic FC", "short": "CEL",
        "c1": (12, 134, 62), "c2": (244, 246, 250), "pattern": "hoops", "shorts": (244, 246, 250), "socks": (244, 246, 250),
        "ac1": (20, 24, 28), "ac2": (12, 134, 62), "formation": FORM_433,
        "squad": [
            ("Kasper", "Schmeichel", "GK", 39, 0.79, 1.89, 1),
            ("Greg", "Taylor", "LB", 28, 0.76, 1.75, 1),
            ("Cameron", "Carter-Vickers", "CB", 28, 0.80, 1.85, 3),
            ("Auston", "Trusty", "CB", 27, 0.76, 1.90, 3),
            ("Alistair", "Johnston", "RB", 27, 0.78, 1.80, 1),
            ("Callum", "McGregor", "CM", 33, 0.80, 1.78, 1),
            ("Reo", "Hatate", "CM", 28, 0.79, 1.72, 2),
            ("Arne", "Engels", "CM", 22, 0.79, 1.84, 1),
            ("Daizen", "Maeda", "LM", 28, 0.80, 1.73, 2),
            ("Adam", "Idah", "CF", 25, 0.77, 1.90, 3),
            ("Nicolas", "Kuhn", "RM", 26, 0.79, 1.74, 1),
            ("Viljami", "Sinisalo", "GK", 24, 0.71, 1.89, 1),
            ("Liam", "Scales", "CB", 27, 0.75, 1.93, 1),
            ("Anthony", "Ralston", "RB", 27, 0.74, 1.78, 1),
            ("Paulo", "Bernardo", "CM", 24, 0.76, 1.81, 1),
            ("Luke", "McCowan", "CM", 28, 0.74, 1.80, 1),
            ("Jota", "Filipe", "LM", 27, 0.79, 1.75, 1),
            ("Yang", "Hyun-Jun", "RM", 24, 0.74, 1.79, 2),
        ],
    },
    {
        "id": 55, "league_id": 13, "folder": "scottishprem", "slug": "rangers",
        "name": "Rangers FC", "short": "RAN",
        "c1": (16, 66, 168), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (20, 22, 26),
        "ac1": (244, 246, 250), "ac2": (16, 66, 168), "formation": FORM_4231,
        "squad": [
            ("Jack", "Butland", "GK", 33, 0.78, 1.96, 1),
            ("Jefte", "Vital", "LB", 22, 0.76, 1.79, 3),
            ("John", "Souttar", "CB", 29, 0.77, 1.86, 1),
            ("Robin", "Propper", "CB", 32, 0.76, 1.90, 1),
            ("James", "Tavernier", "RB", 34, 0.79, 1.82, 1),
            ("Nicolas", "Raskin", "CM", 25, 0.78, 1.79, 1),
            ("Mohamed", "Diomande", "CM", 24, 0.77, 1.79, 4),
            ("Ian", "Hagi", "LM", 27, 0.77, 1.82, 1),
            ("Nedim", "Bajrami", "AM", 27, 0.77, 1.79, 1),
            ("Vaclav", "Cerny", "RM", 28, 0.79, 1.82, 1),
            ("Hamza", "Igamane", "CF", 23, 0.78, 1.81, 2),
            ("Liam", "Kelly", "GK", 30, 0.72, 1.83, 1),
            ("Leon", "Balogun", "CB", 38, 0.74, 1.90, 4),
            ("Ridvan", "Yilmaz", "LB", 25, 0.75, 1.74, 2),
            ("Connor", "Barron", "CM", 23, 0.75, 1.74, 1),
            ("Tom", "Lawrence", "AM", 32, 0.75, 1.75, 1),
            ("Oscar", "Cortes", "LM", 22, 0.74, 1.76, 4),
            ("Cyriel", "Dessers", "CF", 31, 0.76, 1.85, 3),
        ],
    },

    # --- National Teams / Milli Takımlar (league_id=14) ---
    {
        "id": 56, "league_id": 14, "folder": "nationalteams", "slug": "turkey",
        "name": "Türkiye", "short": "TUR", "flag": [(227, 10, 23), (248, 248, 250)], "crescent": True,
        "c1": (227, 10, 23), "c2": (244, 246, 250), "pattern": "chest_band", "shorts": (227, 10, 23), "socks": (227, 10, 23),
        "ac1": (244, 246, 250), "ac2": (227, 10, 23), "formation": FORM_4231,
        "squad": [
            ("Ugurcan", "Cakir", "GK", 30, 0.83, 1.91, 2),
            ("Ferdi", "Kadioglu", "LB", 26, 0.84, 1.74, 2),
            ("Abdulkerim", "Bardakci", "CB", 31, 0.81, 1.85, 2),
            ("Merih", "Demiral", "CB", 28, 0.82, 1.90, 2),
            ("Mert", "Muldur", "RB", 27, 0.80, 1.88, 2),
            ("Hakan", "Calhanoglu", "CM", 32, 0.87, 1.78, 2),
            ("Orkun", "Kokcu", "CM", 25, 0.83, 1.75, 2),
            ("Kenan", "Yildiz", "LM", 21, 0.85, 1.87, 2),
            ("Arda", "Guler", "AM", 21, 0.86, 1.75, 2),
            ("Baris Alper", "Yilmaz", "RM", 26, 0.82, 1.86, 2),
            ("Kerem", "Akturkoglu", "CF", 27, 0.83, 1.73, 2),
            ("Mert", "Gunok", "GK", 37, 0.80, 1.96, 1),
            ("Caglar", "Soyuncu", "CB", 30, 0.80, 1.85, 2),
            ("Zeki", "Celik", "RB", 29, 0.79, 1.80, 2),
            ("Ismail", "Yuksek", "CM", 27, 0.81, 1.83, 2),
            ("Kaan", "Ayhan", "CM", 31, 0.79, 1.85, 2),
            ("Irfan Can", "Kahveci", "RM", 30, 0.81, 1.76, 2),
            ("Semih", "Kilicsoy", "CF", 20, 0.80, 1.78, 2),
        ],
    },
    {
        "id": 57, "league_id": 14, "folder": "nationalteams", "slug": "spain",
        "name": "Spain", "short": "ESP", "flag": [(198, 12, 30), (248, 200, 18), (198, 12, 30)],
        "c1": (198, 12, 30), "c2": (248, 200, 18), "pattern": "solid", "shorts": (18, 42, 108), "socks": (198, 12, 30),
        "ac1": (248, 232, 128), "ac2": (18, 86, 168), "formation": FORM_433,
        "squad": [
            ("Unai", "Simon", "GK", 29, 0.86, 1.90, 1),
            ("Marc", "Cucurella", "LB", 27, 0.84, 1.73, 2),
            ("Robin", "Le Normand", "CB", 29, 0.84, 1.87, 1),
            ("Pau", "Cubarsi", "CB", 19, 0.85, 1.84, 1),
            ("Dani", "Carvajal", "RB", 34, 0.85, 1.73, 2),
            ("Rodri", "Hernandez", "CM", 30, 0.91, 1.91, 1),
            ("Pedri", "Gonzalez", "CM", 23, 0.88, 1.74, 2),
            ("Fabian", "Ruiz", "CM", 30, 0.86, 1.89, 1),
            ("Nico", "Williams", "LM", 23, 0.87, 1.81, 4),
            ("Alvaro", "Morata", "CF", 33, 0.83, 1.89, 2),
            ("Lamine", "Yamal", "RM", 18, 0.88, 1.80, 3),
            ("David", "Raya", "GK", 30, 0.85, 1.83, 2),
            ("Daniel", "Vivian", "CB", 26, 0.83, 1.84, 1),
            ("Alejandro", "Grimaldo", "LB", 30, 0.85, 1.71, 2),
            ("Martin", "Zubimendi", "CM", 27, 0.84, 1.81, 1),
            ("Dani", "Olmo", "AM", 28, 0.86, 1.79, 1),
            ("Mikel", "Oyarzabal", "CF", 29, 0.84, 1.81, 1),
            ("Ferran", "Torres", "RM", 26, 0.82, 1.84, 2),
        ],
    },
    {
        "id": 58, "league_id": 14, "folder": "nationalteams", "slug": "argentina",
        "name": "Argentina", "short": "ARG", "flag": [(116, 172, 223), (248, 248, 250), (116, 172, 223)],
        "c1": (116, 172, 223), "c2": (244, 246, 250), "pattern": "stripes", "shorts": (244, 246, 250), "socks": (116, 172, 223),
        "ac1": (18, 44, 112), "ac2": (116, 172, 223), "formation": FORM_433,
        "squad": [
            ("Emiliano", "Martinez", "GK", 33, 0.88, 1.95, 2),
            ("Nicolas", "Tagliafico", "LB", 33, 0.81, 1.72, 2),
            ("Lisandro", "Martinez", "CB", 28, 0.85, 1.75, 2),
            ("Cristian", "Romero", "CB", 28, 0.86, 1.85, 2),
            ("Nahuel", "Molina", "RB", 28, 0.82, 1.75, 2),
            ("Enzo", "Fernandez", "CM", 25, 0.85, 1.78, 2),
            ("Alexis", "Mac Allister", "CM", 27, 0.87, 1.76, 1),
            ("Rodrigo", "De Paul", "CM", 32, 0.85, 1.80, 2),
            ("Julian", "Alvarez", "LM", 26, 0.87, 1.70, 2),
            ("Lautaro", "Martinez", "CF", 28, 0.89, 1.74, 2),
            ("Lionel", "Messi", "RM", 39, 0.89, 1.70, 1),
            ("Geronimo", "Rulli", "GK", 34, 0.82, 1.89, 2),
            ("Nicolas", "Otamendi", "CB", 38, 0.81, 1.83, 2),
            ("Gonzalo", "Montiel", "RB", 29, 0.80, 1.75, 2),
            ("Leandro", "Paredes", "CM", 32, 0.81, 1.82, 2),
            ("Giovani", "Lo Celso", "CM", 30, 0.81, 1.77, 2),
            ("Nicolas", "Gonzalez", "LM", 28, 0.82, 1.80, 2),
            ("Alejandro", "Garnacho", "LM", 22, 0.82, 1.80, 2),
        ],
    },
    {
        "id": 59, "league_id": 14, "folder": "nationalteams", "slug": "france",
        "name": "France", "short": "FRA", "flag": [(0, 45, 134), (248, 248, 250), (222, 22, 34)], "vert_flag": True,
        "c1": (16, 56, 148), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (212, 22, 34),
        "ac1": (244, 246, 250), "ac2": (16, 56, 148), "formation": FORM_433,
        "squad": [
            ("Mike", "Maignan", "GK", 31, 0.87, 1.91, 4),
            ("Theo", "Hernandez", "LB", 28, 0.87, 1.84, 1),
            ("William", "Saliba", "CB", 25, 0.88, 1.92, 4),
            ("Ibrahima", "Konate", "CB", 27, 0.86, 1.94, 4),
            ("Jules", "Kounde", "RB", 27, 0.86, 1.80, 4),
            ("Aurelien", "Tchouameni", "CM", 26, 0.86, 1.87, 4),
            ("Eduardo", "Camavinga", "CM", 23, 0.85, 1.82, 4),
            ("Antoine", "Griezmann", "CM", 35, 0.84, 1.76, 1),
            ("Kylian", "Mbappe", "LM", 27, 0.91, 1.78, 4),
            ("Marcus", "Thuram", "CF", 28, 0.85, 1.92, 4),
            ("Ousmane", "Dembele", "RM", 29, 0.87, 1.78, 4),
            ("Brice", "Samba", "GK", 32, 0.81, 1.87, 4),
            ("Dayot", "Upamecano", "CB", 27, 0.85, 1.86, 4),
            ("Lucas", "Hernandez", "LB", 30, 0.82, 1.84, 1),
            ("Warren", "Zaire-Emery", "CM", 20, 0.83, 1.78, 3),
            ("Michael", "Olise", "RM", 24, 0.85, 1.84, 4),
            ("Bradley", "Barcola", "LM", 23, 0.84, 1.86, 4),
            ("Randal", "Kolo Muani", "CF", 27, 0.82, 1.87, 4),
        ],
    },
    {
        "id": 60, "league_id": 14, "folder": "nationalteams", "slug": "england",
        "name": "England", "short": "ENG", "flag": [(248, 248, 250), (206, 17, 36)],
        "c1": (244, 246, 250), "c2": (16, 36, 98), "pattern": "solid", "shorts": (16, 36, 98), "socks": (244, 246, 250),
        "ac1": (68, 28, 62), "ac2": (212, 178, 64), "formation": FORM_4231,
        "squad": [
            ("Jordan", "Pickford", "GK", 32, 0.84, 1.85, 1),
            ("Lewis", "Hall", "LB", 21, 0.82, 1.79, 1),
            ("Marc", "Guehi", "CB", 25, 0.84, 1.82, 4),
            ("John", "Stones", "CB", 32, 0.84, 1.88, 1),
            ("Trent", "Alexander-Arnold", "RB", 27, 0.87, 1.75, 3),
            ("Declan", "Rice", "CM", 27, 0.88, 1.88, 1),
            ("Kobbie", "Mainoo", "CM", 21, 0.82, 1.75, 4),
            ("Phil", "Foden", "LM", 26, 0.88, 1.71, 1),
            ("Jude", "Bellingham", "AM", 23, 0.90, 1.86, 3),
            ("Bukayo", "Saka", "RM", 24, 0.88, 1.78, 4),
            ("Harry", "Kane", "CF", 32, 0.89, 1.88, 1),
            ("Dean", "Henderson", "GK", 29, 0.80, 1.88, 1),
            ("Ezri", "Konsa", "CB", 28, 0.83, 1.83, 3),
            ("Kyle", "Walker", "RB", 36, 0.81, 1.83, 3),
            ("Conor", "Gallagher", "CM", 26, 0.82, 1.82, 1),
            ("Cole", "Palmer", "AM", 24, 0.87, 1.85, 1),
            ("Anthony", "Gordon", "LM", 25, 0.83, 1.83, 1),
            ("Ollie", "Watkins", "CF", 30, 0.85, 1.80, 3),
        ],
    },
    {
        "id": 61, "league_id": 14, "folder": "nationalteams", "slug": "brazil",
        "name": "Brazil", "short": "BRA", "flag": [(0, 156, 59), (255, 223, 0), (0, 39, 118)],
        "c1": (255, 212, 0), "c2": (0, 146, 58), "pattern": "solid", "shorts": (0, 56, 152), "socks": (244, 246, 250),
        "ac1": (0, 56, 152), "ac2": (255, 212, 0), "formation": FORM_4231,
        "squad": [
            ("Alisson", "Becker", "GK", 33, 0.88, 1.93, 1),
            ("Carlos", "Augusto", "LB", 27, 0.81, 1.84, 2),
            ("Gabriel", "Magalhaes", "CB", 28, 0.87, 1.90, 3),
            ("Marquinhos", "Aoas", "CB", 32, 0.86, 1.83, 2),
            ("Vanderson", "Campos", "RB", 25, 0.81, 1.80, 3),
            ("Bruno", "Guimaraes", "CM", 28, 0.86, 1.82, 2),
            ("Ederson", "Silva", "CM", 26, 0.85, 1.83, 3),
            ("Vinicius", "Junior", "LM", 25, 0.90, 1.76, 4),
            ("Rodrygo", "Goes", "AM", 25, 0.87, 1.74, 3),
            ("Raphinha", "Belloli", "RM", 29, 0.87, 1.76, 3),
            ("Igor", "Jesus", "CF", 25, 0.82, 1.79, 3),
            ("Ederson", "Moraes", "GK", 32, 0.87, 1.88, 2),
            ("Eder", "Militao", "CB", 28, 0.86, 1.86, 4),
            ("Danilo", "Luiz", "RB", 34, 0.80, 1.84, 3),
            ("Gerson", "Santos", "CM", 29, 0.83, 1.84, 4),
            ("Lucas", "Paqueta", "AM", 28, 0.83, 1.80, 2),
            ("Savinho", "Moreira", "RM", 22, 0.83, 1.76, 3),
            ("Endrick", "Felipe", "CF", 19, 0.82, 1.73, 4),
        ],
    },
    {
        "id": 62, "league_id": 14, "folder": "nationalteams", "slug": "germany",
        "name": "Germany", "short": "GER", "flag": [(18, 18, 20), (221, 0, 0), (255, 206, 0)],
        "c1": (244, 246, 250), "c2": (20, 22, 26), "pattern": "chest_band", "shorts": (20, 22, 26), "socks": (244, 246, 250),
        "ac1": (212, 42, 128), "ac2": (68, 28, 124), "formation": FORM_4231,
        "squad": [
            ("Marc-Andre", "ter Stegen", "GK", 34, 0.87, 1.87, 1),
            ("David", "Raum", "LB", 28, 0.82, 1.80, 1),
            ("Nico", "Schlotterbeck", "CB", 26, 0.85, 1.91, 1),
            ("Antonio", "Rudiger", "CB", 33, 0.86, 1.90, 4),
            ("Joshua", "Kimmich", "RB", 31, 0.87, 1.77, 1),
            ("Robert", "Andrich", "CM", 31, 0.82, 1.89, 1),
            ("Angelo", "Stiller", "CM", 25, 0.83, 1.83, 1),
            ("Jamal", "Musiala", "LM", 23, 0.89, 1.84, 3),
            ("Florian", "Wirtz", "AM", 23, 0.89, 1.77, 1),
            ("Leroy", "Sane", "RM", 30, 0.84, 1.83, 3),
            ("Kai", "Havertz", "CF", 27, 0.84, 1.93, 1),
            ("Oliver", "Baumann", "GK", 36, 0.82, 1.87, 1),
            ("Jonathan", "Tah", "CB", 30, 0.85, 1.95, 4),
            ("Maximilian", "Mittelstadt", "LB", 29, 0.81, 1.80, 1),
            ("Aleksandar", "Pavlovic", "CM", 22, 0.82, 1.88, 1),
            ("Pascal", "Gross", "CM", 35, 0.81, 1.81, 1),
            ("Serge", "Gnabry", "RM", 30, 0.82, 1.76, 3),
            ("Tim", "Kleindienst", "CF", 30, 0.81, 1.94, 1),
        ],
    },
    {
        "id": 63, "league_id": 14, "folder": "nationalteams", "slug": "portugal",
        "name": "Portugal", "short": "POR", "flag": [(0, 102, 42), (218, 22, 34)], "vert_flag": True,
        "c1": (196, 18, 32), "c2": (0, 102, 42), "pattern": "solid", "shorts": (0, 102, 42), "socks": (196, 18, 32),
        "ac1": (236, 240, 248), "ac2": (18, 64, 148), "formation": FORM_433,
        "squad": [
            ("Diogo", "Costa", "GK", 26, 0.86, 1.86, 1),
            ("Nuno", "Mendes", "LB", 24, 0.85, 1.80, 4),
            ("Ruben", "Dias", "CB", 29, 0.88, 1.87, 1),
            ("Goncalo", "Inacio", "CB", 24, 0.84, 1.86, 1),
            ("Diogo", "Dalot", "RB", 27, 0.83, 1.83, 2),
            ("Vitinha", "Ferreira", "CM", 26, 0.87, 1.72, 1),
            ("Joao", "Neves", "CM", 21, 0.85, 1.74, 1),
            ("Bruno", "Fernandes", "CM", 31, 0.87, 1.79, 1),
            ("Rafael", "Leao", "LM", 27, 0.86, 1.88, 4),
            ("Cristiano", "Ronaldo", "CF", 41, 0.86, 1.87, 2),
            ("Bernardo", "Silva", "RM", 31, 0.87, 1.73, 1),
            ("Jose", "Sa", "GK", 33, 0.80, 1.92, 1),
            ("Antonio", "Silva", "CB", 22, 0.83, 1.87, 1),
            ("Joao", "Cancelo", "RB", 32, 0.84, 1.82, 2),
            ("Joao", "Palhinha", "CM", 30, 0.84, 1.90, 1),
            ("Pedro", "Neto", "RM", 26, 0.83, 1.72, 2),
            ("Francisco", "Conceicao", "RM", 23, 0.81, 1.70, 1),
            ("Diogo", "Jota", "CF", 29, 0.84, 1.78, 1),
        ],
    },
    {
        "id": 64, "league_id": 14, "folder": "nationalteams", "slug": "netherlands",
        "name": "Netherlands", "short": "NED", "flag": [(174, 28, 40), (248, 248, 250), (33, 70, 139)],
        "c1": (244, 108, 18), "c2": (20, 22, 26), "pattern": "solid", "shorts": (244, 108, 18), "socks": (244, 108, 18),
        "ac1": (16, 48, 118), "ac2": (244, 108, 18), "formation": FORM_433,
        "squad": [
            ("Bart", "Verbruggen", "GK", 23, 0.82, 1.93, 1),
            ("Micky", "van de Ven", "LB", 25, 0.85, 1.93, 1),
            ("Virgil", "van Dijk", "CB", 35, 0.87, 1.95, 3),
            ("Stefan", "de Vrij", "CB", 34, 0.82, 1.89, 1),
            ("Denzel", "Dumfries", "RB", 30, 0.84, 1.88, 4),
            ("Frenkie", "de Jong", "CM", 29, 0.86, 1.81, 1),
            ("Ryan", "Gravenberch", "CM", 24, 0.85, 1.90, 4),
            ("Tijjani", "Reijnders", "CM", 27, 0.85, 1.85, 3),
            ("Cody", "Gakpo", "LM", 27, 0.85, 1.93, 3),
            ("Memphis", "Depay", "CF", 32, 0.81, 1.76, 3),
            ("Xavi", "Simons", "RM", 23, 0.86, 1.79, 3),
            ("Mark", "Flekken", "GK", 33, 0.80, 1.95, 1),
            ("Matthijs", "de Ligt", "CB", 26, 0.83, 1.89, 1),
            ("Nathan", "Ake", "LB", 31, 0.83, 1.80, 4),
            ("Jeremie", "Frimpong", "RB", 25, 0.85, 1.71, 4),
            ("Teun", "Koopmeiners", "CM", 28, 0.83, 1.84, 1),
            ("Donyell", "Malen", "RM", 27, 0.82, 1.79, 3),
            ("Brian", "Brobbey", "CF", 24, 0.80, 1.80, 4),
        ],
    },
    {
        "id": 65, "league_id": 14, "folder": "nationalteams", "slug": "italy",
        "name": "Italy", "short": "ITA", "flag": [(0, 146, 70), (248, 248, 250), (206, 43, 55)], "vert_flag": True,
        "c1": (16, 86, 188), "c2": (244, 246, 250), "pattern": "solid", "shorts": (244, 246, 250), "socks": (16, 86, 188),
        "ac1": (244, 246, 250), "ac2": (16, 86, 188), "formation": FORM_433,
        "squad": [
            ("Gianluigi", "Donnarumma", "GK", 27, 0.88, 1.96, 1),
            ("Federico", "Dimarco", "LB", 28, 0.86, 1.75, 1),
            ("Alessandro", "Bastoni", "CB", 27, 0.87, 1.90, 1),
            ("Riccardo", "Calafiori", "CB", 24, 0.84, 1.88, 1),
            ("Giovanni", "Di Lorenzo", "RB", 32, 0.82, 1.83, 1),
            ("Sandro", "Tonali", "CM", 26, 0.86, 1.81, 1),
            ("Nicolo", "Barella", "CM", 29, 0.88, 1.75, 1),
            ("Davide", "Frattesi", "CM", 26, 0.82, 1.78, 1),
            ("Mattia", "Zaccagni", "LM", 31, 0.81, 1.77, 1),
            ("Mateo", "Retegui", "CF", 27, 0.84, 1.86, 2),
            ("Federico", "Chiesa", "RM", 28, 0.83, 1.75, 1),
            ("Guglielmo", "Vicario", "GK", 29, 0.84, 1.94, 1),
            ("Alessandro", "Buongiorno", "CB", 27, 0.84, 1.94, 1),
            ("Andrea", "Cambiaso", "LB", 26, 0.83, 1.82, 1),
            ("Samuele", "Ricci", "CM", 24, 0.82, 1.81, 1),
            ("Lorenzo", "Pellegrini", "AM", 30, 0.81, 1.86, 1),
            ("Giacomo", "Raspadori", "AM", 26, 0.80, 1.72, 1),
            ("Moise", "Kean", "CF", 26, 0.82, 1.83, 4),
        ],
    },
    {
        "id": 66, "league_id": 14, "folder": "nationalteams", "slug": "belgium",
        "name": "Belgium", "short": "BEL", "flag": [(18, 18, 20), (253, 218, 36), (222, 22, 34)], "vert_flag": True,
        "c1": (196, 18, 34), "c2": (244, 204, 34), "pattern": "solid", "shorts": (196, 18, 34), "socks": (196, 18, 34),
        "ac1": (118, 178, 224), "ac2": (86, 54, 24), "formation": FORM_4231,
        "squad": [
            ("Thibaut", "Courtois", "GK", 34, 0.88, 2.00, 1),
            ("Maxim", "De Cuyper", "LB", 25, 0.79, 1.82, 1),
            ("Arthur", "Theate", "CB", 26, 0.81, 1.85, 1),
            ("Zeno", "Debast", "CB", 22, 0.80, 1.91, 1),
            ("Timothy", "Castagne", "RB", 30, 0.79, 1.85, 1),
            ("Amadou", "Onana", "CM", 24, 0.83, 1.95, 4),
            ("Youri", "Tielemans", "CM", 29, 0.84, 1.76, 3),
            ("Jeremy", "Doku", "LM", 24, 0.84, 1.73, 4),
            ("Kevin", "De Bruyne", "AM", 35, 0.87, 1.81, 1),
            ("Dodi", "Lukebakio", "RM", 28, 0.81, 1.87, 4),
            ("Romelu", "Lukaku", "CF", 33, 0.84, 1.91, 4),
            ("Koen", "Casteels", "GK", 34, 0.80, 1.97, 1),
            ("Wout", "Faes", "CB", 28, 0.78, 1.87, 1),
            ("Thomas", "Meunier", "RB", 34, 0.77, 1.91, 1),
            ("Romeo", "Lavia", "CM", 22, 0.81, 1.81, 4),
            ("Charles", "De Ketelaere", "AM", 25, 0.83, 1.92, 1),
            ("Leandro", "Trossard", "LM", 31, 0.83, 1.72, 1),
            ("Lois", "Openda", "CF", 26, 0.85, 1.77, 4),
        ],
    },
    {
        "id": 67, "league_id": 14, "folder": "nationalteams", "slug": "croatia",
        "name": "Croatia", "short": "CRO", "flag": [(222, 22, 34), (248, 248, 250), (22, 54, 152)],
        "c1": (218, 22, 34), "c2": (244, 246, 250), "pattern": "parcali", "shorts": (244, 246, 250), "socks": (218, 22, 34),
        "ac1": (16, 44, 128), "ac2": (218, 22, 34), "formation": FORM_433,
        "squad": [
            ("Dominik", "Livakovic", "GK", 31, 0.82, 1.88, 1),
            ("Josko", "Gvardiol", "LB", 24, 0.86, 1.85, 1),
            ("Josip", "Sutalo", "CB", 26, 0.81, 1.90, 1),
            ("Duje", "Caleta-Car", "CB", 29, 0.78, 1.92, 1),
            ("Josip", "Stanisic", "RB", 26, 0.81, 1.87, 1),
            ("Mateo", "Kovacic", "CM", 32, 0.84, 1.77, 1),
            ("Luka", "Modric", "CM", 40, 0.85, 1.72, 1),
            ("Luka", "Sucic", "CM", 23, 0.81, 1.85, 1),
            ("Ivan", "Perisic", "LM", 37, 0.79, 1.86, 1),
            ("Ante", "Budimir", "CF", 34, 0.81, 1.90, 1),
            ("Andrej", "Kramaric", "RM", 35, 0.81, 1.77, 1),
            ("Dominik", "Kotarski", "GK", 26, 0.77, 1.89, 1),
            ("Martin", "Erlic", "CB", 28, 0.77, 1.92, 1),
            ("Borna", "Sosa", "LB", 28, 0.78, 1.87, 1),
            ("Mario", "Pasalic", "CM", 31, 0.80, 1.88, 1),
            ("Martin", "Baturina", "AM", 23, 0.80, 1.72, 1),
            ("Igor", "Matanovic", "CF", 23, 0.76, 1.94, 1),
            ("Franjo", "Ivanovic", "CF", 22, 0.77, 1.85, 1),
        ],
    },
    {
        "id": 68, "league_id": 14, "folder": "nationalteams", "slug": "uruguay",
        "name": "Uruguay", "short": "URU", "flag": [(96, 174, 228), (248, 248, 250)],
        "c1": (96, 174, 228), "c2": (20, 22, 26), "pattern": "solid", "shorts": (20, 22, 26), "socks": (20, 22, 26),
        "ac1": (244, 246, 250), "ac2": (96, 174, 228), "formation": FORM_433,
        "squad": [
            ("Sergio", "Rochet", "GK", 33, 0.79, 1.90, 1),
            ("Mathias", "Olivera", "LB", 28, 0.82, 1.84, 2),
            ("Jose Maria", "Gimenez", "CB", 31, 0.84, 1.85, 2),
            ("Ronald", "Araujo", "CB", 27, 0.86, 1.88, 3),
            ("Nahitan", "Nandez", "RB", 30, 0.79, 1.72, 2),
            ("Manuel", "Ugarte", "CM", 25, 0.83, 1.82, 2),
            ("Federico", "Valverde", "CM", 27, 0.89, 1.82, 1),
            ("Rodrigo", "Bentancur", "CM", 29, 0.82, 1.87, 2),
            ("Maxi", "Araujo", "LM", 26, 0.80, 1.79, 2),
            ("Darwin", "Nunez", "CF", 27, 0.84, 1.87, 2),
            ("Facundo", "Pellistri", "RM", 24, 0.79, 1.74, 2),
            ("Santiago", "Mele", "GK", 28, 0.76, 1.85, 2),
            ("Sebastian", "Caceres", "CB", 26, 0.78, 1.80, 2),
            ("Joaquin", "Piquerez", "LB", 27, 0.80, 1.84, 2),
            ("Giorgian", "de Arrascaeta", "AM", 32, 0.84, 1.72, 2),
            ("Nicolas", "de la Cruz", "CM", 29, 0.81, 1.67, 3),
            ("Brian", "Rodriguez", "LM", 26, 0.77, 1.73, 2),
            ("Miguel", "Merentiel", "CF", 30, 0.80, 1.76, 2),
        ],
    },
    {
        "id": 69, "league_id": 14, "folder": "nationalteams", "slug": "morocco",
        "name": "Morocco", "short": "MAR", "flag": [(193, 39, 45), (0, 98, 51)],
        "c1": (193, 39, 45), "c2": (0, 98, 51), "pattern": "solid", "shorts": (0, 98, 51), "socks": (193, 39, 45),
        "ac1": (244, 246, 250), "ac2": (193, 39, 45), "formation": FORM_433,
        "squad": [
            ("Yassine", "Bounou", "GK", 35, 0.84, 1.95, 2),
            ("Noussair", "Mazraoui", "LB", 28, 0.83, 1.83, 2),
            ("Nayef", "Aguerd", "CB", 30, 0.82, 1.90, 2),
            ("Chadi", "Riad", "CB", 23, 0.78, 1.87, 2),
            ("Achraf", "Hakimi", "RB", 27, 0.87, 1.81, 2),
            ("Sofyan", "Amrabat", "CM", 29, 0.81, 1.85, 2),
            ("Azzedine", "Ounahi", "CM", 26, 0.79, 1.82, 2),
            ("Bilal", "El Khannouss", "CM", 22, 0.80, 1.80, 2),
            ("Abde", "Ezzalzouli", "LM", 24, 0.79, 1.77, 2),
            ("Youssef", "En-Nesyri", "CF", 29, 0.82, 1.88, 2),
            ("Brahim", "Diaz", "RM", 26, 0.84, 1.70, 2),
            ("Munir", "El Kajoui", "GK", 37, 0.75, 1.92, 2),
            ("Adam", "Aznou", "LB", 20, 0.76, 1.78, 2),
            ("Ismael", "Saibari", "CM", 25, 0.80, 1.85, 2),
            ("Amine", "Adli", "LM", 26, 0.80, 1.74, 2),
            ("Eliesse", "Ben Seghir", "LM", 21, 0.81, 1.78, 2),
            ("Soufiane", "Rahimi", "CF", 30, 0.79, 1.81, 2),
            ("Ayoub", "El Kaabi", "CF", 33, 0.80, 1.82, 2),
        ],
    },
    {
        "id": 70, "league_id": 14, "folder": "nationalteams", "slug": "japan",
        "name": "Japan", "short": "JPN", "flag": [(248, 248, 250), (188, 0, 45)],
        "c1": (12, 46, 134), "c2": (244, 246, 250), "pattern": "side_panels", "shorts": (12, 46, 134), "socks": (12, 46, 134),
        "ac1": (244, 246, 250), "ac2": (188, 0, 45), "formation": FORM_4231,
        "squad": [
            ("Zion", "Suzuki", "GK", 23, 0.79, 1.90, 3),
            ("Hiroki", "Ito", "LB", 27, 0.81, 1.88, 2),
            ("Ko", "Itakura", "CB", 29, 0.81, 1.88, 2),
            ("Takehiro", "Tomiyasu", "CB", 27, 0.82, 1.88, 2),
            ("Yukinari", "Sugawara", "RB", 26, 0.79, 1.79, 2),
            ("Wataru", "Endo", "CM", 33, 0.82, 1.78, 2),
            ("Hidemasa", "Morita", "CM", 31, 0.81, 1.77, 2),
            ("Kaoru", "Mitoma", "LM", 29, 0.84, 1.78, 2),
            ("Takumi", "Minamino", "AM", 31, 0.80, 1.74, 2),
            ("Takefusa", "Kubo", "RM", 25, 0.84, 1.73, 2),
            ("Ayase", "Ueda", "CF", 27, 0.80, 1.82, 2),
            ("Keisuke", "Osako", "GK", 26, 0.74, 1.87, 2),
            ("Koki", "Machida", "CB", 28, 0.78, 1.90, 2),
            ("Ao", "Tanaka", "CM", 27, 0.79, 1.80, 2),
            ("Reo", "Hatate", "CM", 28, 0.79, 1.72, 2),
            ("Ritsu", "Doan", "RM", 28, 0.81, 1.72, 2),
            ("Junya", "Ito", "RM", 33, 0.80, 1.76, 2),
            ("Kyogo", "Furuhashi", "CF", 31, 0.79, 1.70, 2),
        ],
    },
    {
        "id": 71, "league_id": 14, "folder": "nationalteams", "slug": "usa",
        "name": "United States", "short": "USA", "flag": [(18, 52, 128), (198, 22, 42), (248, 248, 250)],
        "c1": (244, 246, 250), "c2": (18, 52, 128), "pattern": "chest_band", "shorts": (18, 52, 128), "socks": (244, 246, 250),
        "ac1": (18, 52, 128), "ac2": (198, 22, 42), "formation": FORM_433,
        "squad": [
            ("Matt", "Turner", "GK", 32, 0.78, 1.91, 1),
            ("Antonee", "Robinson", "LB", 28, 0.84, 1.83, 3),
            ("Chris", "Richards", "CB", 26, 0.79, 1.88, 3),
            ("Tim", "Ream", "CB", 38, 0.76, 1.86, 1),
            ("Sergino", "Dest", "RB", 25, 0.80, 1.75, 3),
            ("Tyler", "Adams", "CM", 27, 0.81, 1.75, 3),
            ("Weston", "McKennie", "CM", 27, 0.81, 1.85, 3),
            ("Yunus", "Musah", "CM", 23, 0.79, 1.78, 4),
            ("Christian", "Pulisic", "LM", 27, 0.85, 1.77, 1),
            ("Folarin", "Balogun", "CF", 24, 0.80, 1.78, 4),
            ("Timothy", "Weah", "RM", 26, 0.79, 1.83, 4),
            ("Ethan", "Horvath", "GK", 31, 0.73, 1.94, 1),
            ("Cameron", "Carter-Vickers", "CB", 28, 0.80, 1.85, 3),
            ("Joe", "Scally", "RB", 23, 0.77, 1.84, 1),
            ("Johnny", "Cardoso", "CM", 24, 0.80, 1.86, 2),
            ("Giovanni", "Reyna", "AM", 23, 0.79, 1.85, 2),
            ("Brenden", "Aaronson", "AM", 25, 0.77, 1.77, 1),
            ("Ricardo", "Pepi", "CF", 23, 0.79, 1.85, 2),
        ],
    },
]


def _clamp(v: float, lo: float = 0.35, hi: float = 0.99) -> float:
    return max(lo, min(hi, v))


def generate_role_profile_xml(role: str, base_stat: float) -> Tuple[str, float]:
    """Generate 22 balanced FIFA 27 attributes in <stat>val</stat> format."""
    # Role bias adjustments around base_stat
    bias: Dict[str, float] = {s: 0.0 for s in roster_util.STAT_NAMES}
    if role == "GK":
        for s in ("physical_reaction", "physical_balance", "mental_calmness", "mental_defensivepositioning"):
            bias[s] = 0.08
        for s in ("technical_dribble", "technical_shot", "technical_volley", "mental_offensivepositioning"):
            bias[s] = -0.25
    elif role == "CB":
        for s in ("technical_standingtackle", "technical_slidingtackle", "technical_header", "physical_balance", "mental_defensivepositioning"):
            bias[s] = 0.07
        for s in ("technical_shot", "technical_volley"):
            bias[s] = -0.14
    elif role in ("LB", "RB"):
        for s in ("physical_acceleration", "physical_velocity", "physical_stamina", "technical_highpass", "technical_standingtackle"):
            bias[s] = 0.05
    elif role == "CM":
        for s in ("technical_shortpass", "technical_ballcontrol", "mental_vision", "physical_stamina", "mental_workrate"):
            bias[s] = 0.06
    elif role == "AM":
        for s in ("technical_ballcontrol", "technical_dribble", "technical_shortpass", "mental_vision", "technical_shot"):
            bias[s] = 0.06
    elif role in ("LM", "RM"):
        for s in ("physical_acceleration", "physical_velocity", "physical_agility", "technical_dribble", "technical_highpass"):
            bias[s] = 0.07
    elif role == "CF":
        for s in ("technical_shot", "physical_shotpower", "technical_volley", "mental_offensivepositioning", "technical_header"):
            bias[s] = 0.07

    parts = []
    for stat in roster_util.STAT_NAMES:
        val = _clamp(base_stat + bias.get(stat, 0.0), 0.30, 0.98)
        parts.append(f"<{stat}>{val:.2f}</{stat}>")
    return "".join(parts), _clamp(base_stat, 0.45, 0.96)


def load_font(size: int) -> ImageFont.FreeTypeFont:
    candidates = [
        r"C:\Windows\Fonts\segoeuib.ttf",
        r"C:\Windows\Fonts\arialbd.ttf",
        str(ROOT / "data" / "media" / "fonts" / "alegreya" / "AlegreyaSans-ExtraBold.ttf"),
    ]
    for p in candidates:
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def draw_shield_crest(out_path: Path, short: str, c1: Tuple[int, int, int], c2: Tuple[int, int, int],
                      pattern: str = "solid", flag: List[Tuple[int, int, int]] | None = None,
                      vert_flag: bool = False) -> Image.Image:
    size = 256
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    mask = Image.new("L", (size, size), 0)
    md = ImageDraw.Draw(mask)
    shield_poly = [(36, 28), (220, 28), (220, 146), (128, 232), (36, 146)]
    md.polygon(shield_poly, fill=255)

    fill = Image.new("RGBA", (size, size), (*c1, 255))
    fd = ImageDraw.Draw(fill)
    if flag:
        n = len(flag)
        if vert_flag:
            sw = (184) / n
            for i, col in enumerate(flag):
                fd.rectangle([int(36 + i * sw), 28, int(36 + (i + 1) * sw) + 1, 234], fill=(*col, 255))
        else:
            sh = (204) / n
            for i, col in enumerate(flag):
                fd.rectangle([36, int(28 + i * sh), 222, int(28 + (i + 1) * sh) + 1], fill=(*col, 255))
    elif pattern == "stripes":
        for i in range(5):
            col = c1 if i % 2 == 0 else c2
            fd.rectangle([36 + i * 37, 28, 36 + (i + 1) * 37, 234], fill=(*col, 255))
    elif pattern == "hoops":
        for i in range(6):
            col = c1 if i % 2 == 0 else c2
            fd.rectangle([36, 28 + i * 34, 222, 28 + (i + 1) * 34], fill=(*col, 255))
    elif pattern == "parcali":
        fd.rectangle([128, 28, 222, 234], fill=(*c2, 255))
    elif pattern == "sash":
        fd.polygon([(36, 190), (220, 48), (220, 96), (36, 234)], fill=(*c2, 255))
    elif pattern == "chest_band":
        fd.rectangle([36, 98, 222, 152], fill=(*c2, 255))

    img = Image.composite(fill, img, mask)
    d = ImageDraw.Draw(img)
    d.polygon(shield_poly, outline=(240, 224, 150, 255), width=6)

    # Dark center pill + crisp short code
    d.rounded_rectangle([54, 96, 202, 160], radius=12, fill=(10, 16, 28, 225),
                        outline=(240, 224, 150, 240), width=3)
    f = load_font(44 if len(short) <= 3 else 34)
    bbox = d.textbbox((0, 0), short, font=f)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    d.text((128 - tw / 2, 128 - th / 2 - 4), short, font=f, fill=(255, 255, 255, 255))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path)
    return img


def draw_league_badge(out_path: Path, title: str, c1: Tuple[int, int, int], c2: Tuple[int, int, int]) -> None:
    size = 256
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.ellipse([20, 20, 236, 236], fill=(*c1, 255), outline=(*c2, 255), width=10)
    d.ellipse([36, 36, 220, 220], fill=(12, 20, 38, 235), outline=(255, 255, 255, 190), width=3)
    f = load_font(36 if len(title) <= 6 else 26)
    bbox = d.textbbox((0, 0), title, font=f)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    d.text((128 - tw / 2, 128 - th / 2 - 4), title, font=f, fill=(255, 255, 255, 255))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path)


def build_database() -> None:
    con = sqlite3.connect(str(DB_PATH))
    cur = con.cursor()

    # 1. Regions & Countries
    for rid, rname in NEW_REGIONS:
        cur.execute("INSERT OR IGNORE INTO regions (id, name) VALUES (?, ?)", (rid, rname))
    for cid, rid, cname in NEW_COUNTRIES:
        cur.execute("INSERT OR IGNORE INTO countries (id, region_id, name) VALUES (?, ?, ?)", (cid, rid, cname))

    # 2. Leagues 8..14 + competition badges
    for lid, cid, lname, logo_rel, c1, c2, badge_txt in NEW_LEAGUES:
        cur.execute("DELETE FROM leagues WHERE id = ?", (lid,))
        cur.execute(
            "INSERT INTO leagues (id, country_id, name, logo_url) VALUES (?, ?, ?, ?)",
            (lid, cid, lname, logo_rel),
        )
        draw_league_badge(DB_DIR / logo_rel, badge_txt, c1, c2)

    # 3. Teams 23..71 + players + crests + home/away kits
    max_pid_row = cur.execute("SELECT COALESCE(MAX(id), 0) FROM players WHERE team_id <= 22").fetchone()
    next_player_id = int(max_pid_row[0]) + 1

    # Remove any previous run's extra teams (>= 23) cleanly so script is idempotent
    cur.execute("DELETE FROM players WHERE team_id >= 23")
    cur.execute("DELETE FROM teams WHERE id >= 23")

    for t in EXTRA_TEAMS:
        tid = t["id"]
        lid = t["league_id"]
        folder = t["folder"]
        slug = t["slug"]
        logo_rel = f"images_teams/{folder}/{slug}_logo.png"
        kit_prefix = f"images_teams/{folder}/{slug}"

        c1_str = f"{t['c1'][0]}, {t['c1'][1]}, {t['c1'][2]}"
        c2_str = f"{t['c2'][0]}, {t['c2'][1]}, {t['c2'][2]}"
        cur.execute(
            "INSERT INTO teams (id, league_id, name, shortname, logo_url, kit_url, "
            "tactics_xml, tactics_factory_xml, formation_xml, formation_factory_xml, color1, color2) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            (tid, lid, t["name"], t["short"], logo_rel, kit_prefix,
             TACTICS_BALANCED, TACTICS_BALANCED, t["formation"], t["formation"], c1_str, c2_str),
        )

        # Render crest + 2 kits (kit_01.png & kit_02.png -> convert_all_images_to_ktx2 turns them to .ktx2)
        crest = draw_shield_crest(
            DB_DIR / logo_rel,
            t["short"],
            t["c1"],
            t["c2"],
            t["pattern"],
            flag=t.get("flag"),
            vert_flag=bool(t.get("vert_flag", False)),
        )
        home_spec = dict(
            shirt=t["c1"], sec=t["c2"], acc=t["c2"], pattern=t["pattern"],
            collar=t["c2"], cuff=t["c2"], trim=t["c2"],
            shorts=t["shorts"], shorts_stripe=t["c2"],
            socks=t["socks"], socks_top=t["c2"],
        )
        away_spec = dict(
            shirt=t["ac1"], sec=t["ac2"], acc=t["ac2"], pattern="solid" if t["pattern"] == "stripes" else t["pattern"],
            collar=t["ac2"], cuff=t["ac2"], trim=t["ac2"],
            shorts=t["ac1"], shorts_stripe=t["ac2"],
            socks=t["ac1"], socks_top=t["ac2"],
        )
        for kidx, kspec in ((1, home_spec), (2, away_spec)):
            kit_img = kitgen.create_kit_image(kspec, crest, slug)
            kit_path = DB_DIR / f"{kit_prefix}_kit_0{kidx}.png"
            kit_path.parent.mkdir(parents=True, exist_ok=True)
            kit_img.save(kit_path)

        # Insert 18 players
        hairs = ["short01", "short02", "medium01", "medium02", "bald", "long01"]
        hcols = ["black", "brown", "darkblonde", "blonde"]
        for order_idx, (fn, ln, role, age, base_ovr, height, skin) in enumerate(t["squad"]):
            profile_xml, clamped_base = generate_role_profile_xml(role, base_ovr)
            hairstyle = hairs[(tid * 7 + order_idx) % len(hairs)]
            haircolor = "black" if skin >= 3 else hcols[(tid + order_idx) % len(hcols)]
            weight = round(68.0 + (height - 1.70) * 42.0, 1)
            nat_id = tid if lid == 14 else 0
            nat_order = order_idx if lid == 14 else -1
            cur.execute(
                "INSERT INTO players (id, team_id, nationalteam_id, firstname, lastname, role, age, "
                "base_stat, profile_xml, skincolor, hairstyle, haircolor, height, weight, "
                "formationorder, nationalteamformationorder, skill_cards, style_cards) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, '', '')",
                (
                    next_player_id, tid, nat_id, fn, ln, role, age,
                    round(clamped_base, 3), profile_xml, skin, hairstyle, haircolor,
                    height, weight, order_idx, nat_order,
                ),
            )
            next_player_id += 1

    # Sync FIFA 27 base_stat / profile updates on key original teams (keep existing formationorder & players!)
    con.commit()
    league_cnt = cur.execute("SELECT COUNT(*) FROM leagues").fetchone()[0]
    team_cnt = cur.execute("SELECT COUNT(*) FROM teams").fetchone()[0]
    player_cnt = cur.execute("SELECT COUNT(*) FROM players").fetchone()[0]
    con.close()
    print(f"World FIFA 27 database ready: {league_cnt} leagues, {team_cnt} teams, {player_cnt} players.")


if __name__ == "__main__":
    build_database()
