#!/usr/bin/env python3
"""
Expand data/databases/default/database.sqlite to FULL real league rosters across
15 leagues (including Trendyol Super Lig 18 clubs + Trendyol 1. Lig 20 clubs,
Premier League 20, La Liga 20, Bundesliga 18, Serie A 20, Ligue 1 18,
Eredivisie 18, Liga Portugal 18, Saudi Pro League 18, Scottish Prem 12,
MLS 14, Brasileirao 20, Liga Profesional 14, and 32 National Teams).

Preserves existing team IDs 1..71 and player IDs <= max_existing while
calibrating FC 2027 OVR tiers, generating shield crests + Home/Away kits directly
as KTX 2.0 (.ktx2) textures, and assigning PES 2013 skill/style cards.
"""

from __future__ import annotations

import hashlib
import os
import sqlite3
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from PIL import Image, ImageDraw

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
DB_DIR = ROOT / "data" / "databases" / "default"
DB_PATH = DB_DIR / "database.sqlite"

sys.path.insert(0, str(TOOLS_DIR))
import assign_pes13_cards as card_assign  # noqa: E402
import build_world_fifa27_database as world_db  # noqa: E402
import convert_all_images_to_ktx2 as ktx2conv  # noqa: E402
import update_real_logos_and_kits as kitgen  # noqa: E402
import update_rosters_2026_27 as roster_util  # noqa: E402

FORM_4231 = roster_util.FORMATION_4231
FORM_433 = roster_util.FORMATION_433
TACTICS_BALANCED = roster_util.DEFAULT_TACTICS

SLOT_ROLES = [
    "GK", "LB", "CB", "CB", "RB", "CM", "CM", "LM", "AM", "RM", "CF",
    "GK", "CB", "RB", "CM", "LM", "RM", "CF",
]

REGIONAL_POOLS: Dict[str, Tuple[List[str], List[str], Tuple[int, ...]]] = {
    "tr": (
        ["Uğurcan", "Altay", "Doğan", "Berke", "Eren", "Emirhan", "Taha", "Yunus", "Kerem",
         "Barış", "Oğuz", "İsmail", "Salih", "Orkun", "Mert", "Kaan", "Abdülkerim", "Çağlar",
         "Arda", "Kenan", "Semih", "Enes", "Yusuf", "Halil", "Umut", "Cenk", "Taylan", "Emre",
         "Berkay", "Burak", "Deniz", "Gökhan", "Serdar", "Ömer", "Hasan", "Ali", "Muhammed"],
        ["Yılmaz", "Kaya", "Demir", "Çelik", "Şahin", "Yıldız", "Aydın", "Özdemir", "Arslan",
         "Doğan", "Kılıç", "Aslan", "Çetin", "Kara", "Koç", "Kurt", "Özkan", "Şimşek",
         "Erdoğan", "Aktaş", "Bulut", "Güneş", "Karahan", "Sarı", "Bayrak", "Öztürk", "Türk"],
        (1, 2, 1, 2),
    ),
    "en": (
        ["Jack", "Harry", "Oliver", "Callum", "Declan", "Morgan", "Harvey", "Lewis", "James",
         "Jacob", "Adam", "Ben", "Luke", "Conor", "Charlie", "Elliot", "Kieran", "Mason",
         "Sam", "Nathan", "Tyrone", "Reece", "Cameron", "Liam", "Tom", "Ryan", "Max"],
        ["Smith", "Taylor", "Davies", "Evans", "Walker", "Cook", "Scott", "Ward", "Brooks",
         "Bennett", "Foster", "Harrison", "Reed", "Parker", "Hughes", "Barker", "Clarke",
         "Cooper", "Mitchell", "Edwards", "Turner", "Hall", "Wood", "Robinson"],
        (1, 2, 3, 1),
    ),
    "es": (
        ["Unai", "Alex", "Pablo", "Carlos", "Marcos", "Javi", "Sergio", "Iñaki", "Nico",
         "Mikel", "Aitor", "Dani", "Hugo", "Rubén", "Iván", "Óscar", "Álvaro", "Gonzalo",
         "David", "Adrián", "Diego", "Mario", "Raúl", "Borja", "Aleix"],
        ["García", "Fernández", "González", "Rodríguez", "López", "Martínez", "Sánchez", "Pérez",
         "Gómez", "Martín", "Jiménez", "Ruiz", "Hernández", "Díaz", "Moreno", "Álvarez",
         "Muñoz", "Romero", "Alonso", "Navarro", "Torres", "Vázquez", "Ramos"],
        (1, 2, 2, 1),
    ),
    "de": (
        ["Lukas", "Jonas", "Maximilian", "Felix", "Julian", "Tim", "Noah", "Leon", "Jan",
         "Nico", "Robin", "Kevin", "Marvin", "Philipp", "Niklas", "Florian", "Fabian",
         "Patrick", "Pascal", "Tobias", "Timo", "Bastian", "Moritz", "Lennart"],
        ["Müller", "Schmidt", "Weber", "Meyer", "Wagner", "Becker", "Schulz", "Hoffmann",
         "Koch", "Richter", "Klein", "Wolf", "Schröder", "Neumann", "Braun", "Zimmermann",
         "Krüger", "Hartmann", "Lange", "Schmitt", "Werner", "Keller"],
        (1, 1, 2, 1),
    ),
    "it": (
        ["Marco", "Lorenzo", "Matteo", "Luca", "Alessandro", "Andrea", "Davide", "Simone",
         "Federico", "Riccardo", "Tommaso", "Niccolò", "Gabriele", "Filippo", "Giacomo",
         "Edoardo", "Francesco", "Pietro", "Samuele", "Cristian", "Stefano", "Michele"],
        ["Rossi", "Russo", "Ferrari", "Esposito", "Bianchi", "Romano", "Colombo", "Ricci",
         "Marino", "Greco", "Bruno", "Gallo", "Conti", "De Luca", "Mancini", "Costa",
         "Giordano", "Rizzo", "Lombardi", "Moretti", "Barbieri", "Fontana"],
        (1, 2, 2, 1),
    ),
    "fr": (
        ["Lucas", "Théo", "Hugo", "Enzo", "Maxime", "Romain", "Valentin", "Adrien", "Julien",
         "Baptiste", "Clément", "Thomas", "Moussa", "Ibrahima", "Sofiane", "Rayan", "Yanis",
         "Florian", "Kévin", "Quentin", "Benjamin", "Jordan", "Jonathan"],
        ["Martin", "Bernard", "Dubois", "Moreau", "Laurent", "Simon", "Michel", "Lefebvre",
         "Leroy", "Roux", "Fournier", "Morel", "Girard", "Andre", "Mercier", "Blanc",
         "Diallo", "Traoré", "Konaté", "Camara", "Cissé", "Benali"],
        (1, 3, 4, 2),
    ),
    "nl": (
        ["Sem", "Daan", "Luuk", "Bram", "Thijs", "Tijmen", "Lars", "Stijn", "Jordy", "Bart",
         "Sven", "Koen", "Timo", "Mees", "Joris", "Wouter", "Mats", "Niels", "Joey", "Bas"],
        ["de Jong", "Jansen", "de Vries", "van Dijk", "Bakker", "Visser", "Smit", "Meijer",
         "Mulder", "de Groot", "Bos", "Vos", "Peters", "Hendriks", "van Leeuwen", "Dekker",
         "Brouwer", "de Wit", "Vermeer", "Kuiper"],
        (1, 2, 1, 3),
    ),
    "pt": (
        ["Diogo", "Tiago", "João", "Pedro", "Gonçalo", "Rodrigo", "Rúben", "Tomás", "Nuno",
         "Miguel", "Filipe", "André", "Bruno", "Rafael", "Ricardo", "Fábio", "Vítor", "Hugo"],
        ["Silva", "Santos", "Ferreira", "Pereira", "Oliveira", "Costa", "Rodrigues", "Martins",
         "Jesus", "Sousa", "Fernandes", "Gonçalves", "Gomes", "Lopes", "Marques", "Alves",
         "Almeida", "Ribeiro", "Carvalho", "Teixeira"],
        (2, 2, 3, 1),
    ),
    "sa": (
        ["Mohammed", "Salem", "Abdullah", "Fahad", "Sultan", "Nasser", "Hassan", "Khalid",
         "Abdulrahman", "Yasser", "Nawaf", "Saud", "Ali", "Omar", "Tariq", "Firas", "Saleh"],
        ["Al-Dosari", "Al-Shahrani", "Al-Ghamdi", "Al-Harbi", "Al-Qahtani", "Al-Muwallad",
         "Al-Otaibi", "Al-Zahrani", "Al-Subaie", "Al-Amri", "Kanno", "Al-Buraikan", "Al-Shehri",
         "Al-Malki", "Al-Tamimi", "Al-Bulaihi", "Al-Najei"],
        (3, 3, 2, 4),
    ),
    "br": (
        ["Gabriel", "Lucas", "Matheus", "Pedro", "Rafael", "Bruno", "Gustavo", "Thiago",
         "Rodrigo", "Felipe", "Danilo", "Vitor", "Caio", "Igor", "Yuri", "Léo", "Eduardo", "Murilo"],
        ["Silva", "Santos", "Oliveira", "Souza", "Pereira", "Costa", "Rodrigues", "Almeida",
         "Nascimento", "Lima", "Araújo", "Fernandes", "Carvalho", "Gomes", "Martins", "Rocha",
         "Ribeiro", "Teixeira", "Mendes"],
        (2, 3, 4, 2),
    ),
    "ar": (
        ["Agustín", "Santiago", "Facundo", "Mateo", "Valentín", "Nicolás", "Tomás", "Franco",
         "Ignacio", "Matías", "Luciano", "Gonzalo", "Federico", "Ezequiel", "Lucas", "Gastón"],
        ["González", "Rodríguez", "Gómez", "Fernández", "López", "Díaz", "Martínez", "Pérez",
         "Romero", "Sánchez", "Sosa", "Torres", "Álvarez", "Ruiz", "Ramírez", "Flores",
         "Acosta", "Benítez", "Medina"],
        (1, 2, 2, 1),
    ),
    "sco": (
        ["Craig", "Callum", "Liam", "Fraser", "Stuart", "Scott", "Lewis", "Kieran", "Ryan",
         "Ross", "Jamie", "Alistair", "Ewan", "Cameron", "Connor", "Jack", "Dylan"],
        ["MacLeod", "Campbell", "Stewart", "Thomson", "Robertson", "Anderson", "MacDonald",
         "Reid", "Murray", "Taylor", "Wilson", "Brown", "Clark", "Fraser", "McGregor", "Ferguson"],
        (1, 1, 1, 2),
    ),
    "mls": (
        ["Tyler", "Jordan", "Christian", "Walker", "Brandon", "Cole", "Paxten", "Jack",
         "Diego", "Carlos", "Mateo", "Lucas", "Sean", "Miles", "Kellyn", "Jesus"],
        ["Miller", "Brooks", "Morris", "Zimmerman", "Roldan", "Acosta", "Morales", "Ferreira",
         "Vazquez", "Reynolds", "Sands", "Clark", "Aaronson", "Pulisic", "Carter", "Gomez"],
        (1, 2, 3, 4),
    ),
    "eu": (
        ["Luka", "Nikola", "Mateo", "Marko", "Stefan", "Filip", "Jan", "Tomas", "Viktor",
         "Erik", "Emil", "Jonas", "Mikkel", "Kasper", "Oliver", "Alex", "David", "Daniel"],
        ["Novak", "Kowalski", "Horvat", "Petrov", "Kovacs", "Nieminen", "Lindqvist", "Eriksen",
         "Hansen", "Nielsen", "Jovanovic", "Popescu", "Kralj", "Bauer", "Varga", "Toth"],
        (1, 1, 2, 1),
    ),
    "af": (
        ["Moussa", "Ibrahim", "Youssef", "Achraf", "Amadou", "Cheikh", "Ismaël", "Sadio",
         "Idrissa", "Kalidou", "Pape", "Victor", "Wilfried", "Serge", "Franck", "Mohamed"],
        ["Diallo", "Kouyaté", "Ndiaye", "Traoré", "Sarr", "Gueye", "Mendy", "Camara",
         "Toure", "Bamba", "Zaha", "Kessie", "Koné", "Hakimi", "Bounou", "El Kaabi"],
        (4, 4, 3, 4),
    ),
    "as": (
        ["Min-Jae", "Hee-Chan", "Kang-In", "Jae-Sung", "Hyun-Woo", "Seung-Ho", "Young-Gwon",
         "Takefusa", "Kaoru", "Ritsu", "Ao", "Ko", "Jackson", "Mathew", "Craig", "Riley"],
        ["Kim", "Lee", "Park", "Choi", "Jung", "Hwang", "Son", "Tanaka", "Ito", "Endo",
         "Mitoma", "Doan", "Duke", "Goodwin", "Irvine", "Baccus"],
        (2, 1, 2, 1),
    ),
}

# League metadata for new leagues (id=15 Trendyol 1. Lig added alongside existing 1..14)
EXTRA_LEAGUES = [
    (15, 5, "Trendyol 1. Lig", "images_competitions/trendyol1lig.ktx2", (185, 22, 34), (242, 244, 248), "1. LİG"),
]

# Highlighted stars / updated players for new clubs (plus existing clubs preserved).
# Entry format:
#   (league_id, folder, slug, name, shortname, base_ovr, c1, c2, pattern, ac1, ac2, pool, featured_stars)
# featured_stars = list of (first, last, role, age, ovr, height, skin)
NEW_CLUBS: List[tuple] = [
    # ==================== TRENDYOL SÜPER LİG (league_id = 5) ====================
    (5, "superlig", "goztepe", "Göztepe", "GOZ", 0.75, (214, 24, 32), (245, 204, 24), "parcali",
     (245, 246, 250), (214, 24, 32), "tr", [
        ("Mateusz", "Lis", "GK", 29, 0.77, 1.92, 1),
        ("Heliton", "Tito", "CB", 30, 0.76, 1.95, 3),
        ("Malcolm", "Bokele", "CB", 26, 0.76, 1.88, 4),
        ("Anthony", "Dennis", "CM", 22, 0.75, 1.79, 4),
        ("Romulo", "Cardoso", "CF", 24, 0.79, 1.93, 2),
        ("Juan", "Santos", "CF", 24, 0.77, 1.81, 3),
    ]),
    (5, "superlig", "eyupspor", "Eyüpspor", "EYP", 0.74, (112, 42, 146), (238, 198, 46), "solid",
     (244, 246, 250), (112, 42, 146), "tr", [
        ("Berke", "Özer", "GK", 26, 0.78, 1.91, 1),
        ("Caner", "Erkin", "LB", 37, 0.74, 1.81, 1),
        ("Robin", "Yalçın", "CB", 32, 0.75, 1.85, 1),
        ("Melih", "Kabasakal", "CM", 30, 0.74, 1.78, 1),
        ("Emre", "Akbaba", "AM", 33, 0.76, 1.80, 1),
        ("Mame", "Thiam", "CF", 33, 0.77, 1.85, 4),
    ]),
    (5, "superlig", "konyaspor", "Konyaspor", "KON", 0.73, (22, 128, 56), (244, 246, 250), "stripes",
     (244, 246, 250), (22, 128, 56), "tr", [
        ("Deniz", "Ertaş", "GK", 21, 0.74, 1.91, 1),
        ("Guilherme", "Sityá", "LB", 36, 0.74, 1.79, 2),
        ("Adil", "Demirbağ", "CB", 28, 0.75, 1.86, 1),
        ("Marko", "Jevtović", "CM", 33, 0.74, 1.92, 1),
        ("Pedrinho", "Moreira", "AM", 29, 0.75, 1.74, 2),
        ("Blaz", "Kramer", "CF", 30, 0.75, 1.91, 1),
    ]),
    (5, "superlig", "rizespor", "Çaykur Rizespor", "RIZ", 0.74, (18, 134, 62), (24, 92, 184), "stripes",
     (244, 246, 250), (18, 134, 62), "tr", [
        ("Ivo", "Grbić", "GK", 30, 0.76, 1.95, 1),
        ("Taha", "Şahin", "RB", 25, 0.75, 1.78, 1),
        ("Samet", "Akaydin", "CB", 32, 0.75, 1.90, 1),
        ("Amir", "Hadžiahmetović", "CM", 29, 0.76, 1.79, 1),
        ("Ibrahim", "Olawoyin", "AM", 28, 0.76, 1.75, 4),
        ("Ali", "Sowe", "CF", 32, 0.76, 1.91, 4),
    ]),
    (5, "superlig", "alanyaspor", "Alanyaspor", "ALA", 0.73, (238, 108, 22), (22, 132, 62), "solid",
     (244, 246, 250), (238, 108, 22), "tr", [
        ("Ertuğrul", "Taşkıran", "GK", 36, 0.74, 1.91, 1),
        ("Fidan", "Aliti", "CB", 32, 0.74, 1.82, 1),
        ("Florent", "Hadergjonaj", "RB", 31, 0.75, 1.82, 1),
        ("Efecan", "Karaca", "RM", 36, 0.75, 1.66, 1),
        ("Sergio", "Córdova", "CF", 29, 0.75, 1.88, 3),
    ]),
    (5, "superlig", "gaziantepfk", "Gaziantep FK", "GFK", 0.72, (206, 26, 34), (20, 22, 28), "stripes",
     (244, 246, 250), (206, 26, 34), "tr", [
        ("Mustafa", "Burak Bozan", "GK", 25, 0.73, 1.90, 1),
        ("Arda", "Kızıldağ", "CB", 27, 0.74, 1.87, 1),
        ("Alexandru", "Maxim", "AM", 35, 0.76, 1.77, 1),
        ("Deian", "Sorescu", "RM", 28, 0.75, 1.76, 1),
        ("David", "Okereke", "CF", 28, 0.75, 1.82, 4),
    ]),
    (5, "superlig", "kasimpasa", "Kasımpaşa", "KAS", 0.73, (18, 66, 152), (244, 246, 250), "stripes",
     (20, 24, 32), (18, 66, 152), "tr", [
        ("Andreas", "Gianniotis", "GK", 33, 0.75, 1.90, 1),
        ("Claudio", "Winck", "RB", 32, 0.74, 1.79, 2),
        ("Haris", "Hajradinović", "AM", 32, 0.77, 1.79, 1),
        ("Mamadou", "Fall", "RM", 34, 0.75, 1.78, 4),
        ("Nuno", "da Costa", "CF", 35, 0.75, 1.84, 3),
    ]),
    (5, "superlig", "kocaelispor", "Kocaelispor", "KOC", 0.72, (16, 128, 58), (18, 20, 26), "stripes",
     (244, 246, 250), (16, 128, 58), "tr", [
        ("Gökhan", "Değirmenci", "GK", 37, 0.73, 1.88, 1),
        ("Ahmet", "Oğuz", "RB", 33, 0.73, 1.77, 1),
        ("Pedrinho", "Ferreira", "CM", 29, 0.74, 1.76, 2),
        ("Ryan", "Mendes", "LM", 36, 0.75, 1.75, 4),
        ("Markao", "Amaral", "CF", 32, 0.75, 1.96, 3),
    ]),
    (5, "superlig", "genclerbirligi", "Gençlerbirliği", "GB", 0.71, (208, 22, 34), (20, 22, 26), "stripes",
     (244, 246, 250), (208, 22, 34), "tr", [
        ("Erhan", "Erentürk", "GK", 31, 0.72, 1.87, 1),
        ("Sinan", "Osmanoğlu", "CB", 36, 0.72, 1.93, 1),
        ("Metehan", "Mimaroğlu", "LM", 32, 0.73, 1.78, 1),
        ("Amilton", "Silva", "RM", 36, 0.73, 1.73, 3),
    ]),
    (5, "superlig", "amedsk", "Amed SK", "AMD", 0.71, (16, 134, 58), (208, 28, 36), "stripes",
     (244, 246, 250), (16, 134, 58), "tr", [
        ("Nurullah", "Aslan", "GK", 29, 0.72, 1.94, 1),
        ("Ömer", "Bayram", "LB", 34, 0.72, 1.76, 1),
        ("Adama", "Traoré", "CM", 31, 0.74, 1.81, 4),
        ("Max", "Gradel", "LM", 38, 0.74, 1.75, 4),
        ("Britt", "Assombalonga", "CF", 33, 0.74, 1.77, 4),
    ]),
    (5, "superlig", "erzurumspor", "Erzurumspor FK", "ERZ", 0.70, (24, 96, 186), (244, 246, 250), "solid",
     (244, 246, 250), (24, 96, 186), "tr", [
        ("Ataberk", "Dadakdeniz", "GK", 27, 0.71, 1.89, 1),
        ("Orhan", "Ovacıklı", "RB", 37, 0.70, 1.77, 1),
        ("Eren", "Tozlu", "CF", 35, 0.73, 1.83, 1),
    ]),
    (5, "superlig", "corumfk", "Çorum FK", "COR", 0.70, (206, 26, 34), (22, 24, 30), "solid",
     (244, 246, 250), (206, 26, 34), "tr", [
        ("Hasan", "Hüseyin Akınay", "GK", 32, 0.71, 1.87, 1),
        ("Ferhat", "Yazgan", "CM", 33, 0.72, 1.79, 1),
        ("Thomas", "Verheydt", "CF", 34, 0.73, 1.92, 1),
    ]),

    # ==================== TRENDYOL 1. LİG (league_id = 15, 20 clubs) ====================
    (15, "1lig", "antalyaspor", "Antalyaspor", "ANT", 0.72, (214, 22, 34), (244, 246, 250), "stripes",
     (244, 246, 250), (214, 22, 34), "tr", [
        ("Kenan", "Pirić", "GK", 31, 0.74, 1.90, 1),
        ("Veysel", "Sarı", "CB", 37, 0.72, 1.84, 1),
        ("Güray", "Vural", "LB", 38, 0.73, 1.77, 1),
        ("Sam", "Larsson", "LM", 33, 0.74, 1.79, 1),
        ("Adolfo", "Gaich", "CF", 27, 0.74, 1.90, 2),
    ]),
    (15, "1lig", "kayserispor", "Kayserispor", "KAY", 0.71, (226, 178, 22), (208, 22, 34), "parcali",
     (244, 246, 250), (208, 22, 34), "tr", [
        ("Bilal", "Bayazit", "GK", 27, 0.74, 1.88, 1),
        ("Gökhan", "Sazdağı", "RB", 31, 0.73, 1.79, 1),
        ("Ali", "Karimi", "CM", 32, 0.73, 1.85, 2),
        ("Miguel", "Cardoso", "LM", 32, 0.74, 1.76, 2),
        ("Duckens", "Nazon", "CF", 32, 0.74, 1.80, 4),
    ]),
    (15, "1lig", "karagumruk", "Fatih Karagümrük", "FKG", 0.71, (206, 26, 34), (20, 22, 26), "stripes",
     (244, 246, 250), (206, 26, 34), "tr", [
        ("Emre", "Bilgin", "GK", 22, 0.71, 1.88, 1),
        ("Emir", "Tintiş", "LB", 22, 0.71, 1.77, 1),
        ("Marius", "Tresor Doh", "CM", 22, 0.72, 1.80, 4),
        ("Wesley", "Moraes", "CF", 29, 0.74, 1.91, 3),
    ]),
    (15, "1lig", "sivasspor", "Sivasspor", "SIV", 0.71, (214, 26, 34), (244, 246, 250), "stripes",
     (244, 246, 250), (214, 26, 34), "tr", [
        ("Ali", "Şaşal Vural", "GK", 35, 0.72, 1.87, 1),
        ("Uğur", "Çiftçi", "LB", 34, 0.73, 1.78, 1),
        ("Charis", "Charisis", "CM", 31, 0.73, 1.78, 1),
        ("Rey", "Manaj", "CF", 29, 0.76, 1.82, 1),
    ]),
    (15, "1lig", "bodrumfk", "Bodrum FK", "BOD", 0.70, (16, 134, 62), (244, 246, 250), "solid",
     (244, 246, 250), (16, 134, 62), "tr", [
        ("Diogo", "Sousa", "GK", 27, 0.72, 1.94, 2),
        ("Ondřej", "Čelůstka", "CB", 37, 0.71, 1.89, 1),
        ("Fredy", "Ribeiro", "CM", 36, 0.72, 1.71, 4),
        ("George", "Puşcaş", "CF", 30, 0.73, 1.88, 1),
    ]),
    (15, "1lig", "adanademir", "Adana Demirspor", "ADS", 0.69, (22, 92, 186), (112, 194, 246), "stripes",
     (244, 246, 250), (22, 92, 186), "tr", [
        ("Deniz", "Dönmezer", "GK", 18, 0.70, 1.88, 1),
        ("Semih", "Güler", "CB", 31, 0.71, 1.86, 1),
        ("Tayfun", "Aydoğan", "CM", 30, 0.71, 1.77, 1),
        ("Yusuf", "Barası", "CF", 23, 0.72, 1.80, 1),
    ]),
    (15, "1lig", "bursaspor", "Bursaspor", "BUR", 0.70, (16, 136, 62), (244, 246, 250), "stripes",
     (244, 246, 250), (16, 136, 62), "tr", [
        ("Anıl", "Atağ", "GK", 35, 0.70, 1.87, 1),
        ("Furkan", "Emre Ünver", "CB", 29, 0.70, 1.85, 1),
        ("Musa", "Çağıran", "CM", 33, 0.71, 1.80, 1),
        ("Ahmet", "İlhan Özek", "RM", 38, 0.71, 1.75, 1),
    ]),
    (15, "1lig", "pendikspor", "Pendikspor", "PEN", 0.69, (206, 26, 36), (244, 246, 250), "solid",
     (244, 246, 250), (206, 26, 36), "tr", []),
    (15, "1lig", "istanbulspor", "İstanbulspor", "IST", 0.69, (238, 198, 22), (20, 22, 26), "stripes",
     (244, 246, 250), (238, 198, 22), "tr", []),
    (15, "1lig", "bandirmaspor", "Bandırmaspor", "BAN", 0.69, (132, 24, 52), (244, 246, 250), "solid",
     (244, 246, 250), (132, 24, 52), "tr", []),
    (15, "1lig", "boluspor", "Boluspor", "BOL", 0.68, (206, 26, 36), (244, 246, 250), "stripes",
     (244, 246, 250), (206, 26, 36), "tr", []),
    (15, "1lig", "igdirfk", "Iğdır FK", "IGD", 0.69, (16, 134, 62), (244, 246, 250), "solid",
     (244, 246, 250), (16, 134, 62), "tr", []),
    (15, "1lig", "erokspor", "Esenler Erokspor", "ERK", 0.68, (18, 134, 64), (240, 206, 24), "solid",
     (244, 246, 250), (18, 134, 64), "tr", []),
    (15, "1lig", "keciorengucu", "Keçiörengücü", "KEC", 0.68, (124, 48, 146), (244, 246, 250), "solid",
     (244, 246, 250), (124, 48, 146), "tr", []),
    (15, "1lig", "manisafk", "Manisa FK", "MFK", 0.68, (20, 22, 26), (244, 246, 250), "stripes",
     (244, 246, 250), (20, 22, 26), "tr", []),
    (15, "1lig", "sariyer", "Sarıyer", "SAR", 0.67, (24, 88, 184), (244, 246, 250), "stripes",
     (244, 246, 250), (24, 88, 184), "tr", []),
    (15, "1lig", "vanspor", "Vanspor FK", "VAN", 0.67, (206, 26, 36), (20, 22, 26), "solid",
     (244, 246, 250), (206, 26, 36), "tr", []),
    (15, "1lig", "batmanpetrol", "Batman Petrolspor", "BTP", 0.67, (208, 26, 34), (244, 246, 250), "stripes",
     (244, 246, 250), (208, 26, 34), "tr", []),
    (15, "1lig", "mardin1969", "Mardin 1969 SK", "MRD", 0.66, (206, 26, 34), (24, 72, 152), "solid",
     (244, 246, 250), (206, 26, 34), "tr", []),
    (15, "1lig", "muglaspor", "Muğlaspor", "MUG", 0.66, (18, 134, 62), (244, 246, 250), "solid",
     (244, 246, 250), (18, 134, 62), "tr", []),

    # ==================== PREMIER LEAGUE (league_id = 1, +12 => 20 total) ====================
    (1, "premierleague", "brighton", "Brighton & Hove Albion", "BHA", 0.79, (22, 92, 186), (244, 246, 250), "stripes",
     (238, 212, 42), (22, 92, 186), "en", [
        ("Bart", "Verbruggen", "GK", 24, 0.81, 1.93, 1),
        ("Jan Paul", "van Hecke", "CB", 26, 0.80, 1.89, 1),
        ("Carlos", "Baleba", "CM", 22, 0.81, 1.78, 4),
        ("Kaoru", "Mitoma", "LM", 29, 0.82, 1.78, 2),
        ("Yankuba", "Minteh", "RM", 22, 0.80, 1.80, 4),
        ("Danny", "Welbeck", "CF", 35, 0.79, 1.85, 4),
    ]),
    (1, "premierleague", "bournemouth", "AFC Bournemouth", "BOU", 0.78, (206, 22, 34), (20, 22, 26), "stripes",
     (244, 246, 250), (206, 22, 34), "en", [
        ("Illia", "Zabarnyi", "CB", 24, 0.80, 1.89, 1),
        ("Justin", "Kluivert", "AM", 27, 0.81, 1.71, 3),
        ("Antoine", "Semenyo", "RM", 26, 0.81, 1.85, 4),
        ("Evanilson", "Barbosa", "CF", 26, 0.80, 1.83, 2),
    ]),
    (1, "premierleague", "crystalpalace", "Crystal Palace", "CRY", 0.78, (24, 72, 168), (206, 26, 36), "stripes",
     (244, 246, 250), (24, 72, 168), "en", [
        ("Dean", "Henderson", "GK", 29, 0.80, 1.88, 1),
        ("Marc", "Guéhi", "CB", 26, 0.83, 1.82, 4),
        ("Adam", "Wharton", "CM", 22, 0.81, 1.82, 1),
        ("Ismaïla", "Sarr", "RM", 28, 0.79, 1.85, 4),
        ("Jean-Philippe", "Mateta", "CF", 29, 0.81, 1.92, 4),
    ]),
    (1, "premierleague", "fulham", "Fulham FC", "FUL", 0.78, (244, 246, 250), (22, 24, 28), "solid",
     (22, 24, 28), (244, 246, 250), "en", [
        ("Bernd", "Leno", "GK", 34, 0.81, 1.90, 1),
        ("Antonee", "Robinson", "LB", 29, 0.82, 1.83, 3),
        ("Joachim", "Andersen", "CB", 30, 0.80, 1.92, 1),
        ("Emile", "Smith Rowe", "AM", 26, 0.79, 1.82, 1),
        ("Raúl", "Jiménez", "CF", 35, 0.79, 1.87, 2),
    ]),
    (1, "premierleague", "westham", "West Ham United", "WHU", 0.78, (124, 34, 62), (102, 182, 234), "solid",
     (244, 246, 250), (124, 34, 62), "en", [
        ("Alphonse", "Areola", "GK", 33, 0.80, 1.95, 2),
        ("Aaron", "Wan-Bissaka", "RB", 28, 0.80, 1.83, 4),
        ("Lucas", "Paquetá", "AM", 29, 0.82, 1.80, 2),
        ("Mohammed", "Kudus", "RM", 26, 0.83, 1.77, 4),
        ("Jarrod", "Bowen", "CF", 29, 0.83, 1.75, 1),
    ]),
    (1, "premierleague", "nottingham", "Nottingham Forest", "NFO", 0.79, (214, 22, 34), (244, 246, 250), "solid",
     (244, 246, 250), (214, 22, 34), "en", [
        ("Matz", "Sels", "GK", 34, 0.80, 1.88, 1),
        ("Murillo", "Santiago", "CB", 24, 0.82, 1.84, 3),
        ("Nikola", "Milenković", "CB", 28, 0.81, 1.95, 1),
        ("Morgan", "Gibbs-White", "AM", 26, 0.82, 1.78, 3),
        ("Callum", "Hudson-Odoi", "LM", 25, 0.79, 1.78, 4),
        ("Chris", "Wood", "CF", 34, 0.81, 1.91, 1),
    ]),
    (1, "premierleague", "brentford", "Brentford FC", "BRE", 0.77, (214, 22, 34), (244, 246, 250), "stripes",
     (24, 36, 72), (102, 186, 244), "en", [
        ("Mark", "Flekken", "GK", 33, 0.79, 1.95, 1),
        ("Nathan", "Collins", "CB", 25, 0.79, 1.93, 1),
        ("Mikkel", "Damsgaard", "AM", 26, 0.80, 1.80, 1),
        ("Yoane", "Wissa", "CF", 30, 0.81, 1.76, 4),
    ]),
    (1, "premierleague", "everton", "Everton FC", "EVE", 0.77, (22, 68, 164), (244, 246, 250), "solid",
     (22, 24, 30), (22, 68, 164), "en", [
        ("Jordan", "Pickford", "GK", 32, 0.83, 1.85, 1),
        ("Jarrad", "Branthwaite", "CB", 24, 0.82, 1.95, 1),
        ("Iliman", "Ndiaye", "LM", 26, 0.79, 1.80, 4),
        ("Dominic", "Calvert-Lewin", "CF", 29, 0.78, 1.87, 3),
    ]),
    (1, "premierleague", "wolves", "Wolverhampton Wanderers", "WOL", 0.76, (242, 168, 22), (20, 22, 26), "solid",
     (20, 22, 26), (242, 168, 22), "en", [
        ("José", "Sá", "GK", 33, 0.79, 1.92, 1),
        ("Rayan", "Aït-Nouri", "LB", 25, 0.80, 1.80, 2),
        ("João", "Gomes", "CM", 25, 0.80, 1.76, 2),
        ("Jørgen", "Strand Larsen", "CF", 26, 0.79, 1.93, 1),
    ]),
    (1, "premierleague", "leeds", "Leeds United", "LEE", 0.75, (244, 246, 250), (24, 72, 168), "solid",
     (24, 72, 168), (242, 204, 24), "en", [
        ("Illan", "Meslier", "GK", 26, 0.77, 1.97, 1),
        ("Ethan", "Ampadu", "CB", 26, 0.77, 1.83, 3),
        ("Wilfried", "Gnonto", "RM", 22, 0.77, 1.70, 4),
        ("Joël", "Piroe", "CF", 27, 0.77, 1.85, 1),
    ]),
    (1, "premierleague", "sunderland", "Sunderland AFC", "SUN", 0.74, (208, 22, 34), (244, 246, 250), "stripes",
     (24, 42, 86), (244, 246, 250), "en", [
        ("Anthony", "Patterson", "GK", 26, 0.75, 1.88, 1),
        ("Jobe", "Bellingham", "CM", 21, 0.77, 1.88, 3),
        ("Chris", "Rigg", "AM", 19, 0.75, 1.77, 1),
    ]),
    (1, "premierleague", "coventry", "Coventry City", "COV", 0.74, (94, 184, 242), (244, 246, 250), "solid",
     (22, 34, 68), (94, 184, 242), "en", [
        ("Haji", "Wright", "CF", 28, 0.76, 1.93, 4),
        ("Jack", "Rudoni", "AM", 25, 0.75, 1.83, 1),
    ]),

    # ==================== LA LIGA (league_id = 4, +14 => 20 total) ====================
    (4, "primeradivision", "realbetis", "Real Betis", "BET", 0.79, (18, 142, 68), (244, 246, 250), "stripes",
     (22, 114, 54), (244, 246, 250), "es", [
        ("Giovani", "Lo Celso", "AM", 30, 0.82, 1.77, 2),
        ("Isco", "Alarcón", "AM", 34, 0.83, 1.76, 1),
        ("Johnny", "Cardoso", "CM", 25, 0.80, 1.86, 2),
        ("Abde", "Ezzalzouli", "LM", 24, 0.79, 1.77, 2),
    ]),
    (4, "primeradivision", "sevillafc", "Sevilla FC", "SEV", 0.78, (244, 246, 250), (208, 22, 34), "solid",
     (208, 22, 34), (244, 246, 250), "es", [
        ("Ørjan", "Nyland", "GK", 36, 0.78, 1.92, 1),
        ("Loïc", "Badé", "CB", 26, 0.80, 1.91, 4),
        ("Dodi", "Lukébakio", "RM", 29, 0.81, 1.87, 4),
        ("Isaac", "Romero", "CF", 26, 0.78, 1.84, 1),
    ]),
    (4, "primeradivision", "valencia", "Valencia CF", "VAL", 0.77, (244, 246, 250), (22, 24, 30), "solid",
     (242, 128, 24), (22, 24, 30), "es", [
        ("Cristhian", "Mosquera", "CB", 22, 0.80, 1.91, 2),
        ("José", "Gayà", "LB", 31, 0.81, 1.72, 1),
        ("Javi", "Guerra", "CM", 23, 0.80, 1.87, 1),
        ("Hugo", "Duro", "CF", 26, 0.79, 1.78, 1),
    ]),
    (4, "primeradivision", "girona", "Girona FC", "GIR", 0.78, (214, 24, 34), (244, 246, 250), "stripes",
     (24, 48, 108), (244, 246, 250), "es", [
        ("Paulo", "Gazzaniga", "GK", 34, 0.80, 1.96, 1),
        ("Miguel", "Gutiérrez", "LB", 25, 0.81, 1.80, 1),
        ("Yangel", "Herrera", "CM", 28, 0.80, 1.84, 2),
        ("Abel", "Ruiz", "CF", 26, 0.78, 1.82, 1),
    ]),
    (4, "primeradivision", "celtavigo", "Celta Vigo", "CEL", 0.77, (112, 192, 242), (244, 246, 250), "solid",
     (24, 48, 108), (112, 192, 242), "es", [
        ("Óscar", "Mingueza", "RB", 27, 0.79, 1.84, 1),
        ("Iago", "Aspas", "CF", 39, 0.81, 1.76, 1),
    ]),
    (4, "primeradivision", "osasuna", "CA Osasuna", "OSA", 0.77, (186, 22, 34), (20, 34, 78), "solid",
     (244, 246, 250), (186, 22, 34), "es", [
        ("Sergio", "Herrera", "GK", 33, 0.79, 1.92, 1),
        ("Aimar", "Oroz", "AM", 24, 0.80, 1.77, 1),
        ("Ante", "Budimir", "CF", 35, 0.80, 1.90, 1),
    ]),
    (4, "primeradivision", "mallorca", "RCD Mallorca", "MLL", 0.76, (214, 24, 34), (22, 24, 30), "solid",
     (244, 246, 250), (214, 24, 34), "es", [
        ("Sergi", "Darder", "CM", 32, 0.79, 1.80, 1),
        ("Vedat", "Muriqi", "CF", 32, 0.80, 1.94, 1),
    ]),
    (4, "primeradivision", "rayovallecano", "Rayo Vallecano", "RAY", 0.76, (244, 246, 250), (214, 24, 34), "sash",
     (20, 22, 28), (214, 24, 34), "es", [
        ("Isi", "Palazón", "RM", 31, 0.79, 1.69, 1),
        ("Álvaro", "García", "LM", 33, 0.79, 1.68, 1),
    ]),
    (4, "primeradivision", "getafe", "Getafe CF", "GET", 0.75, (22, 84, 178), (244, 246, 250), "solid",
     (206, 26, 36), (244, 246, 250), "es", [
        ("David", "Soria", "GK", 33, 0.79, 1.92, 1),
        ("Mauro", "Arambarri", "CM", 31, 0.78, 1.75, 2),
    ]),
    (4, "primeradivision", "alaves", "Deportivo Alavés", "ALA", 0.75, (24, 86, 178), (244, 246, 250), "stripes",
     (244, 246, 250), (24, 86, 178), "es", []),
    (4, "primeradivision", "laspalmas", "UD Las Palmas", "LPA", 0.75, (246, 206, 22), (24, 88, 182), "solid",
     (24, 88, 182), (246, 206, 22), "es", []),
    (4, "primeradivision", "valladolid", "Real Valladolid", "VLL", 0.74, (118, 34, 146), (244, 246, 250), "stripes",
     (244, 246, 250), (118, 34, 146), "es", []),
    (4, "primeradivision", "elche", "Elche CF", "ELC", 0.74, (244, 246, 250), (18, 136, 58), "chest_band",
     (18, 136, 58), (244, 246, 250), "es", []),
    (4, "primeradivision", "deportivo", "Deportivo La Coruña", "DEP", 0.74, (24, 86, 178), (244, 246, 250), "stripes",
     (24, 28, 36), (24, 86, 178), "es", []),

    # ==================== BUNDESLIGA (league_id = 2, +13 => 18 total) ====================
    (2, "1bundesliga", "stuttgart", "VfB Stuttgart", "VFB", 0.80, (244, 246, 250), (206, 26, 36), "chest_band",
     (206, 26, 36), (244, 246, 250), "de", [
        ("Alexander", "Nübel", "GK", 30, 0.81, 1.93, 1),
        ("Maximilian", "Mittelstädt", "LB", 29, 0.81, 1.80, 1),
        ("Angelo", "Stiller", "CM", 25, 0.82, 1.83, 1),
        ("Enzo", "Millot", "AM", 24, 0.81, 1.75, 2),
        ("Deniz", "Undav", "CF", 30, 0.82, 1.79, 1),
        ("Ermedin", "Demirović", "CF", 28, 0.80, 1.85, 1),
    ]),
    (2, "1bundesliga", "freiburg", "SC Freiburg", "SCF", 0.78, (208, 22, 34), (20, 22, 26), "solid",
     (244, 246, 250), (208, 22, 34), "de", [
        ("Noah", "Atubolu", "GK", 24, 0.79, 1.90, 4),
        ("Vincenzo", "Grifo", "LM", 33, 0.81, 1.80, 1),
        ("Ritsu", "Doan", "RM", 28, 0.80, 1.72, 2),
    ]),
    (2, "1bundesliga", "gladbach", "Borussia Mönchengladbach", "BMG", 0.77, (244, 246, 250), (20, 22, 26), "solid",
     (18, 128, 56), (244, 246, 250), "de", [
        ("Tim", "Kleindienst", "CF", 31, 0.80, 1.94, 1),
        ("Rocco", "Reitz", "CM", 24, 0.79, 1.76, 1),
    ]),
    (2, "1bundesliga", "hoffenheim", "TSG Hoffenheim", "TSG", 0.76, (22, 92, 186), (244, 246, 250), "solid",
     (244, 246, 250), (22, 92, 186), "de", [
        ("Oliver", "Baumann", "GK", 36, 0.81, 1.87, 1),
        ("Andrej", "Kramarić", "AM", 35, 0.81, 1.77, 1),
    ]),
    (2, "1bundesliga", "mainz05", "Mainz 05", "M05", 0.77, (206, 26, 36), (244, 246, 250), "solid",
     (244, 246, 250), (206, 26, 36), "de", [
        ("Nadiem", "Amiri", "CM", 29, 0.80, 1.78, 2),
        ("Jonathan", "Burkardt", "CF", 26, 0.81, 1.81, 1),
    ]),
    (2, "1bundesliga", "werderbremen", "Werder Bremen", "SVW", 0.76, (18, 136, 68), (244, 246, 250), "solid",
     (244, 246, 250), (18, 136, 68), "de", [
        ("Romano", "Schmid", "AM", 26, 0.79, 1.68, 1),
        ("Marvin", "Ducksch", "CF", 32, 0.78, 1.88, 1),
    ]),
    (2, "1bundesliga", "augsburg", "FC Augsburg", "FCA", 0.75, (244, 246, 250), (206, 26, 36), "solid",
     (20, 96, 52), (244, 246, 250), "de", []),
    (2, "1bundesliga", "koeln", "1. FC Köln", "KOE", 0.75, (244, 246, 250), (206, 26, 36), "solid",
     (206, 26, 36), (244, 246, 250), "de", []),
    (2, "1bundesliga", "schalke04", "FC Schalke 04", "S04", 0.75, (22, 86, 178), (244, 246, 250), "solid",
     (244, 246, 250), (22, 86, 178), "de", []),
    (2, "1bundesliga", "heidenheim", "1. FC Heidenheim", "FCH", 0.74, (22, 54, 132), (206, 26, 36), "solid",
     (244, 246, 250), (22, 54, 132), "de", []),
    (2, "1bundesliga", "bochum", "VfL Bochum", "BOC", 0.74, (22, 74, 168), (244, 246, 250), "solid",
     (244, 246, 250), (22, 74, 168), "de", []),
    (2, "1bundesliga", "paderborn", "SC Paderborn 07", "SCP", 0.73, (22, 86, 178), (20, 22, 26), "stripes",
     (244, 246, 250), (22, 86, 178), "de", []),
    (2, "1bundesliga", "elversberg", "SV Elversberg", "ELV", 0.72, (20, 22, 26), (244, 246, 250), "solid",
     (244, 246, 250), (20, 22, 26), "de", []),

    # ==================== SERIE A (league_id = 6, +14 => 20 total) ====================
    (6, "seriea", "lazio", "SS Lazio", "LAZ", 0.80, (112, 188, 242), (244, 246, 250), "solid",
     (20, 32, 68), (112, 188, 242), "it", [
        ("Ivan", "Provedel", "GK", 32, 0.80, 1.94, 1),
        ("Nicolò", "Rovella", "CM", 24, 0.81, 1.79, 1),
        ("Mattia", "Zaccagni", "LM", 31, 0.82, 1.77, 1),
        ("Taty", "Castellanos", "CF", 28, 0.80, 1.79, 2),
    ]),
    (6, "seriea", "fiorentina", "Fiorentina", "FIO", 0.79, (104, 42, 152), (244, 246, 250), "solid",
     (244, 246, 250), (104, 42, 152), "it", [
        ("David", "de Gea", "GK", 35, 0.83, 1.92, 1),
        ("Dodô", "Domilson", "RB", 27, 0.80, 1.66, 3),
        ("Albert", "Guðmundsson", "AM", 29, 0.81, 1.77, 1),
        ("Moise", "Kean", "CF", 26, 0.82, 1.83, 4),
    ]),
    (6, "seriea", "bologna", "Bologna FC 1909", "BOL", 0.79, (22, 42, 86), (186, 22, 34), "stripes",
     (244, 246, 250), (186, 22, 34), "it", [
        ("Łukasz", "Skorupski", "GK", 35, 0.80, 1.87, 1),
        ("Lewis", "Ferguson", "CM", 27, 0.81, 1.81, 1),
        ("Riccardo", "Orsolini", "RM", 29, 0.82, 1.83, 1),
        ("Santiago", "Castro", "CF", 22, 0.79, 1.79, 2),
    ]),
    (6, "seriea", "torino", "Torino FC", "TOR", 0.77, (124, 28, 42), (244, 246, 250), "solid",
     (244, 246, 250), (124, 28, 42), "it", [
        ("Vanja", "Milinković-Savić", "GK", 29, 0.80, 2.02, 1),
        ("Samuele", "Ricci", "CM", 25, 0.81, 1.81, 1),
        ("Duván", "Zapata", "CF", 35, 0.80, 1.89, 4),
    ]),
    (6, "seriea", "udinese", "Udinese Calcio", "UDI", 0.76, (244, 246, 250), (20, 22, 26), "stripes",
     (24, 62, 138), (242, 206, 24), "it", [
        ("Jaka", "Bijol", "CB", 27, 0.79, 1.90, 1),
        ("Lorenzo", "Lucca", "CF", 26, 0.79, 2.01, 1),
    ]),
    (6, "seriea", "como", "Como 1907", "COM", 0.77, (22, 86, 178), (244, 246, 250), "solid",
     (244, 246, 250), (22, 86, 178), "it", [
        ("Nico", "Paz", "AM", 22, 0.81, 1.86, 2),
        ("Assane", "Diao", "RM", 21, 0.78, 1.85, 4),
    ]),
    (6, "seriea", "genoa", "Genoa CFC", "GEN", 0.76, (186, 22, 34), (22, 42, 86), "parcali",
     (244, 246, 250), (186, 22, 34), "it", []),
    (6, "seriea", "cagliari", "Cagliari", "CAG", 0.75, (186, 22, 34), (22, 42, 86), "parcali",
     (244, 246, 250), (186, 22, 34), "it", []),
    (6, "seriea", "parma", "Parma Calcio", "PAR", 0.75, (244, 246, 250), (20, 22, 26), "solid",
     (242, 198, 22), (22, 54, 138), "it", []),
    (6, "seriea", "lecce", "US Lecce", "LEC", 0.74, (242, 196, 22), (208, 22, 34), "stripes",
     (244, 246, 250), (208, 22, 34), "it", []),
    (6, "seriea", "monza", "AC Monza", "MON", 0.74, (208, 22, 34), (244, 246, 250), "solid",
     (244, 246, 250), (208, 22, 34), "it", []),
    (6, "seriea", "sassuolo", "US Sassuolo", "SAS", 0.75, (18, 136, 58), (20, 22, 26), "stripes",
     (244, 246, 250), (18, 136, 58), "it", []),
    (6, "seriea", "venezia", "Venezia FC", "VEN", 0.73, (20, 22, 26), (236, 118, 24), "chest_band",
     (244, 246, 250), (18, 128, 62), "it", []),
    (6, "seriea", "frosinone", "Frosinone", "FRO", 0.73, (244, 204, 22), (24, 86, 178), "solid",
     (24, 86, 178), (244, 204, 22), "it", []),

    # ==================== LIGUE 1 (league_id = 7, +14 => 18 total) ====================
    (7, "ligue1", "lille", "Lille OSC", "LIL", 0.80, (206, 24, 34), (22, 38, 82), "solid",
     (244, 246, 250), (206, 24, 34), "fr", [
        ("Lucas", "Chevalier", "GK", 24, 0.83, 1.89, 1),
        ("Benjamin", "André", "CM", 36, 0.80, 1.80, 1),
        ("Edon", "Zhegrova", "RM", 27, 0.81, 1.81, 1),
        ("Jonathan", "David", "CF", 26, 0.83, 1.78, 4),
    ]),
    (7, "ligue1", "nice", "OGC Nice", "NIC", 0.78, (206, 24, 34), (20, 22, 26), "stripes",
     (244, 246, 250), (206, 24, 34), "fr", [
        ("Marcin", "Bułka", "GK", 27, 0.81, 1.99, 1),
        ("Dante", "Bonfim", "CB", 42, 0.77, 1.88, 3),
        ("Evann", "Guessand", "CF", 25, 0.80, 1.85, 4),
    ]),
    (7, "ligue1", "lens", "RC Lens", "RCL", 0.78, (238, 198, 22), (208, 22, 34), "stripes",
     (20, 22, 28), (238, 198, 22), "fr", [
        ("Brice", "Samba", "GK", 32, 0.81, 1.87, 4),
        ("Facundo", "Medina", "CB", 27, 0.80, 1.84, 2),
    ]),
    (7, "ligue1", "rennes", "Stade Rennais", "REN", 0.78, (208, 24, 34), (20, 22, 26), "solid",
     (244, 246, 250), (208, 24, 34), "fr", [
        ("Seko", "Fofana", "CM", 31, 0.80, 1.85, 4),
        ("Arnaud", "Kalimuendo", "CF", 24, 0.79, 1.75, 4),
    ]),
    (7, "ligue1", "strasbourg", "RC Strasbourg", "RCS", 0.77, (22, 96, 188), (244, 246, 250), "solid",
     (244, 246, 250), (22, 96, 188), "fr", [
        ("Andrey", "Santos", "CM", 22, 0.80, 1.80, 2),
        ("Emanuel", "Emegha", "CF", 23, 0.79, 1.95, 4),
    ]),
    (7, "ligue1", "brest", "Stade Brestois", "SB29", 0.77, (208, 24, 34), (244, 246, 250), "solid",
     (244, 246, 250), (208, 24, 34), "fr", []),
    (7, "ligue1", "toulouse", "Toulouse FC", "TFC", 0.76, (104, 42, 152), (244, 246, 250), "stripes",
     (244, 246, 250), (104, 42, 152), "fr", []),
    (7, "ligue1", "parisfc", "Paris FC", "PFC", 0.75, (22, 48, 108), (244, 246, 250), "solid",
     (244, 246, 250), (22, 48, 108), "fr", []),
    (7, "ligue1", "auxerre", "AJ Auxerre", "AJA", 0.75, (244, 246, 250), (24, 92, 184), "solid",
     (24, 92, 184), (244, 246, 250), "fr", []),
    (7, "ligue1", "angers", "Angers SCO", "ANG", 0.73, (20, 22, 26), (244, 246, 250), "stripes",
     (244, 246, 250), (20, 22, 26), "fr", []),
    (7, "ligue1", "lehavre", "Le Havre AC", "HAC", 0.73, (22, 52, 108), (112, 192, 242), "parcali",
     (244, 246, 250), (22, 52, 108), "fr", []),
    (7, "ligue1", "lorient", "FC Lorient", "FCL", 0.74, (238, 108, 22), (20, 22, 26), "solid",
     (244, 246, 250), (238, 108, 22), "fr", []),
    (7, "ligue1", "troyes", "ES Troyes AC", "EST", 0.72, (24, 88, 178), (244, 246, 250), "solid",
     (244, 246, 250), (24, 88, 178), "fr", []),
    (7, "ligue1", "lemans", "Le Mans FC", "MFC", 0.71, (206, 26, 36), (242, 198, 24), "solid",
     (244, 246, 250), (206, 26, 36), "fr", []),

    # ==================== EREDIVISIE (league_id = 3, +15 => 18 total) ====================
    (3, "eredivisie", "azalkmaar", "AZ Alkmaar", "AZ", 0.77, (208, 24, 34), (244, 246, 250), "solid",
     (22, 32, 68), (208, 24, 34), "nl", []),
    (3, "eredivisie", "fctwente", "FC Twente", "TWE", 0.76, (208, 24, 34), (244, 246, 250), "solid",
     (24, 48, 92), (244, 246, 250), "nl", []),
    (3, "eredivisie", "fcutrecht", "FC Utrecht", "UTR", 0.75, (208, 24, 34), (244, 246, 250), "sash",
     (244, 246, 250), (208, 24, 34), "nl", []),
    (3, "eredivisie", "sparta", "Sparta Rotterdam", "SPA", 0.73, (208, 24, 34), (244, 246, 250), "stripes",
     (24, 32, 62), (244, 246, 250), "nl", []),
    (3, "eredivisie", "nec", "NEC Nijmegen", "NEC", 0.73, (208, 24, 34), (18, 134, 58), "parcali",
     (244, 246, 250), (208, 24, 34), "nl", []),
    (3, "eredivisie", "goahead", "Go Ahead Eagles", "GAE", 0.73, (208, 24, 34), (242, 204, 24), "solid",
     (244, 246, 250), (208, 24, 34), "nl", []),
    (3, "eredivisie", "heerenveen", "SC Heerenveen", "HEE", 0.73, (22, 86, 178), (244, 246, 250), "stripes",
     (20, 24, 32), (22, 86, 178), "nl", []),
    (3, "eredivisie", "fortunasittard", "Fortuna Sittard", "FOR", 0.72, (242, 204, 24), (18, 134, 58), "stripes",
     (244, 246, 250), (18, 134, 58), "nl", []),
    (3, "eredivisie", "fcgroningen", "FC Groningen", "GRO", 0.72, (18, 134, 58), (244, 246, 250), "stripes",
     (24, 36, 72), (18, 134, 58), "nl", []),
    (3, "eredivisie", "peczwolle", "PEC Zwolle", "PEC", 0.71, (22, 86, 178), (244, 246, 250), "hoops",
     (244, 246, 250), (22, 86, 178), "nl", []),
    (3, "eredivisie", "nacbreda", "NAC Breda", "NAC", 0.71, (242, 204, 24), (20, 22, 26), "sash",
     (20, 22, 26), (242, 204, 24), "nl", []),
    (3, "eredivisie", "heracles", "Heracles Almelo", "HER", 0.71, (20, 22, 26), (244, 246, 250), "stripes",
     (244, 246, 250), (20, 22, 26), "nl", []),
    (3, "eredivisie", "willemii", "Willem II", "WIL", 0.70, (208, 24, 34), (22, 86, 178), "stripes",
     (244, 246, 250), (208, 24, 34), "nl", []),
    (3, "eredivisie", "rkcwaalwijk", "RKC Waalwijk", "RKC", 0.70, (242, 204, 24), (22, 86, 178), "solid",
     (22, 86, 178), (242, 204, 24), "nl", []),
    (3, "eredivisie", "excelsior", "Excelsior", "EXC", 0.70, (20, 22, 26), (208, 24, 34), "solid",
     (244, 246, 250), (20, 22, 26), "nl", []),

    # ==================== LIGA PORTUGAL (league_id = 8, +15 => 18 total) ====================
    (8, "ligaportugal", "braga", "SC Braga", "SCB", 0.79, (206, 24, 34), (244, 246, 250), "solid",
     (244, 246, 250), (206, 24, 34), "pt", []),
    (8, "ligaportugal", "vitoria", "Vitória SC", "VSC", 0.76, (244, 246, 250), (20, 22, 26), "solid",
     (20, 22, 26), (244, 246, 250), "pt", []),
    (8, "ligaportugal", "santaclara", "Santa Clara", "STC", 0.74, (206, 24, 34), (244, 246, 250), "solid",
     (244, 246, 250), (206, 24, 34), "pt", []),
    (8, "ligaportugal", "famalicao", "FC Famalicão", "FAM", 0.74, (22, 52, 128), (244, 246, 250), "solid",
     (244, 246, 250), (22, 52, 128), "pt", []),
    (8, "ligaportugal", "moreirense", "Moreirense FC", "MOR", 0.73, (18, 134, 62), (244, 246, 250), "hoops",
     (244, 246, 250), (18, 134, 62), "pt", []),
    (8, "ligaportugal", "casa_pia", "Casa Pia AC", "CAS", 0.73, (20, 22, 26), (244, 246, 250), "solid",
     (244, 246, 250), (20, 22, 26), "pt", []),
    (8, "ligaportugal", "estoril", "Estoril Praia", "EST", 0.73, (242, 204, 24), (22, 68, 148), "solid",
     (22, 68, 148), (242, 204, 24), "pt", []),
    (8, "ligaportugal", "rioave", "Rio Ave FC", "RIO", 0.73, (18, 134, 62), (244, 246, 250), "stripes",
     (244, 246, 250), (18, 134, 62), "pt", []),
    (8, "ligaportugal", "arouca", "FC Arouca", "ARO", 0.72, (242, 204, 24), (22, 74, 156), "solid",
     (22, 74, 156), (242, 204, 24), "pt", []),
    (8, "ligaportugal", "gilvicente", "Gil Vicente", "GIL", 0.72, (208, 24, 34), (22, 68, 152), "solid",
     (244, 246, 250), (208, 24, 34), "pt", []),
    (8, "ligaportugal", "nacional", "CD Nacional", "NAC", 0.71, (20, 22, 26), (244, 246, 250), "stripes",
     (244, 246, 250), (20, 22, 26), "pt", []),
    (8, "ligaportugal", "estrela", "Estrela da Amadora", "EAM", 0.71, (208, 24, 34), (18, 134, 62), "solid",
     (244, 246, 250), (208, 24, 34), "pt", []),
    (8, "ligaportugal", "avs", "AVS Futebol", "AVS", 0.70, (208, 24, 34), (244, 246, 250), "solid",
     (244, 246, 250), (208, 24, 34), "pt", []),
    (8, "ligaportugal", "boavista", "Boavista FC", "BOA", 0.72, (20, 22, 26), (244, 246, 250), "hoops",
     (242, 168, 22), (20, 22, 26), "pt", []),
    (8, "ligaportugal", "farense", "SC Farense", "FAR", 0.70, (20, 22, 26), (244, 246, 250), "parcali",
     (244, 246, 250), (20, 22, 26), "pt", []),

    # ==================== SAUDI PRO LEAGUE (league_id = 9, +14 => 18 total) ====================
    (9, "saudipro", "alqadsiah", "Al-Qadsiah", "QAD", 0.76, (208, 24, 34), (242, 204, 24), "solid",
     (244, 246, 250), (208, 24, 34), "sa", [("Pierre-Emerick", "Aubameyang", "CF", 37, 0.80, 1.87, 4), ("Nacho", "Fernández", "CB", 36, 0.79, 1.80, 1)]),
    (9, "saudipro", "alshabab", "Al-Shabab", "SHB", 0.75, (20, 22, 26), (244, 246, 250), "solid",
     (244, 246, 250), (20, 22, 26), "sa", [("Yannick", "Carrasco", "LM", 33, 0.80, 1.81, 1)]),
    (9, "saudipro", "alettifaq", "Al-Ettifaq", "ETT", 0.74, (18, 134, 62), (208, 24, 34), "solid",
     (244, 246, 250), (18, 134, 62), "sa", [("Georginio", "Wijnaldum", "CM", 35, 0.78, 1.75, 4)]),
    (9, "saudipro", "altaawoun", "Al-Taawoun", "TAA", 0.73, (242, 204, 24), (22, 68, 152), "solid",
     (22, 68, 152), (242, 204, 24), "sa", []),
    (9, "saudipro", "alfateh", "Al-Fateh", "FAT", 0.72, (22, 92, 186), (18, 134, 62), "solid", (244, 246, 250), (22, 92, 186), "sa", []),
    (9, "saudipro", "alriyadh", "Al-Riyadh", "RIY", 0.71, (208, 24, 34), (20, 22, 26), "stripes", (244, 246, 250), (208, 24, 34), "sa", []),
    (9, "saudipro", "alkhaleej", "Al-Khaleej", "KHL", 0.71, (242, 204, 24), (18, 134, 62), "solid", (18, 134, 62), (242, 204, 24), "sa", []),
    (9, "saudipro", "alokhdood", "Al-Okhdood", "OKH", 0.70, (22, 74, 168), (244, 246, 250), "solid", (244, 246, 250), (22, 74, 168), "sa", []),
    (9, "saudipro", "alfayha", "Al-Fayha", "FAY", 0.70, (238, 108, 22), (22, 74, 168), "solid", (244, 246, 250), (238, 108, 22), "sa", []),
    (9, "saudipro", "damac", "Damac FC", "DAM", 0.70, (208, 24, 34), (242, 204, 24), "solid", (244, 246, 250), (208, 24, 34), "sa", []),
    (9, "saudipro", "alwehda", "Al-Wehda", "WEH", 0.70, (208, 24, 34), (244, 246, 250), "solid", (244, 246, 250), (208, 24, 34), "sa", []),
    (9, "saudipro", "alkholood", "Al-Kholood", "KHD", 0.69, (186, 22, 34), (244, 246, 250), "solid", (244, 246, 250), (186, 22, 34), "sa", []),
    (9, "saudipro", "alraed", "Al-Raed", "RAE", 0.69, (208, 24, 34), (20, 22, 26), "solid", (244, 246, 250), (208, 24, 34), "sa", []),
    (9, "saudipro", "alorobah", "Al-Orobah", "ORO", 0.68, (18, 134, 62), (242, 204, 24), "solid", (244, 246, 250), (18, 134, 62), "sa", []),

    # ==================== MAJOR LEAGUE SOCCER (league_id = 10, +11 => 14 total) ====================
    (10, "mls", "columbus", "Columbus Crew", "CLB", 0.75, (242, 204, 24), (20, 22, 26), "solid", (20, 22, 26), (242, 204, 24), "mls", []),
    (10, "mls", "fccincinnati", "FC Cincinnati", "CIN", 0.75, (22, 62, 138), (238, 92, 24), "solid", (244, 246, 250), (22, 62, 138), "mls", []),
    (10, "mls", "seattle", "Seattle Sounders", "SEA", 0.74, (64, 178, 54), (22, 62, 138), "solid", (22, 62, 138), (64, 178, 54), "mls", []),
    (10, "mls", "nycfc", "New York City FC", "NYC", 0.74, (108, 184, 242), (22, 42, 86), "solid", (22, 42, 86), (108, 184, 242), "mls", []),
    (10, "mls", "nyredbulls", "New York Red Bulls", "RBNY", 0.74, (244, 246, 250), (208, 24, 34), "solid", (208, 24, 34), (244, 246, 250), "mls", []),
    (10, "mls", "atlanta", "Atlanta United", "ATL", 0.74, (186, 22, 34), (20, 22, 26), "stripes", (244, 246, 250), (186, 22, 34), "mls", []),
    (10, "mls", "philadelphia", "Philadelphia Union", "PHI", 0.73, (18, 38, 78), (198, 168, 72), "center_band", (244, 246, 250), (18, 38, 78), "mls", []),
    (10, "mls", "orlando", "Orlando City", "ORL", 0.74, (104, 42, 152), (238, 198, 46), "solid", (244, 246, 250), (104, 42, 152), "mls", []),
    (10, "mls", "sandiego", "San Diego FC", "SD", 0.74, (22, 42, 82), (82, 198, 232), "solid", (244, 246, 250), (22, 42, 82), "mls", [("Hirving", "Lozano", "LM", 31, 0.79, 1.75, 2)]),
    (10, "mls", "vancouver", "Vancouver Whitecaps", "VAN", 0.73, (244, 246, 250), (22, 52, 118), "chest_band", (22, 52, 118), (244, 246, 250), "mls", []),
    (10, "mls", "houston", "Houston Dynamo", "HOU", 0.73, (238, 108, 22), (20, 22, 26), "solid", (20, 22, 26), (238, 108, 22), "mls", []),

    # ==================== BRASILEIRÃO SÉRIE A (league_id = 11, +17 => 20 total) ====================
    (11, "brasileirao", "atleticomg", "Atlético Mineiro", "CAM", 0.77, (20, 22, 26), (244, 246, 250), "stripes", (244, 246, 250), (20, 22, 26), "br", [("Hulk", "Paraíba", "CF", 40, 0.79, 1.80, 3)]),
    (11, "brasileirao", "internacional", "SC Internacional", "INT", 0.77, (208, 24, 34), (244, 246, 250), "solid", (244, 246, 250), (208, 24, 34), "br", []),
    (11, "brasileirao", "saopaulo", "São Paulo FC", "SAO", 0.77, (244, 246, 250), (208, 24, 34), "chest_band", (208, 24, 34), (20, 22, 26), "br", [("Lucas", "Moura", "AM", 34, 0.79, 1.72, 2)]),
    (11, "brasileirao", "corinthians", "SC Corinthians", "COR", 0.77, (244, 246, 250), (20, 22, 26), "solid", (20, 22, 26), (244, 246, 250), "br", [("Memphis", "Depay", "CF", 32, 0.80, 1.76, 4)]),
    (11, "brasileirao", "cruzeiro", "Cruzeiro EC", "CRU", 0.76, (22, 74, 168), (244, 246, 250), "solid", (244, 246, 250), (22, 74, 168), "br", []),
    (11, "brasileirao", "bahia", "EC Bahia", "BAH", 0.75, (22, 74, 168), (208, 24, 34), "stripes", (244, 246, 250), (22, 74, 168), "br", []),
    (11, "brasileirao", "fortaleza", "Fortaleza EC", "FOR", 0.76, (22, 68, 152), (208, 24, 34), "hoops", (244, 246, 250), (22, 68, 152), "br", []),
    (11, "brasileirao", "fluminense", "Fluminense FC", "FLU", 0.76, (124, 26, 42), (18, 118, 58), "stripes", (244, 246, 250), (124, 26, 42), "br", []),
    (11, "brasileirao", "gremio", "Grêmio FBPA", "GRE", 0.76, (72, 168, 234), (20, 22, 26), "stripes", (244, 246, 250), (72, 168, 234), "br", []),
    (11, "brasileirao", "vasco", "Vasco da Gama", "VAS", 0.75, (244, 246, 250), (20, 22, 26), "sash", (20, 22, 26), (244, 246, 250), "br", []),
    (11, "brasileirao", "santos", "Santos FC", "SAN", 0.76, (244, 246, 250), (20, 22, 26), "solid", (20, 22, 26), (244, 246, 250), "br", [("Neymar", "Jr", "AM", 34, 0.83, 1.75, 2)]),
    (11, "brasileirao", "bragantino", "RB Bragantino", "RBB", 0.74, (244, 246, 250), (208, 24, 34), "solid", (20, 32, 68), (208, 24, 34), "br", []),
    (11, "brasileirao", "vitoria_br", "EC Vitória", "VIT", 0.72, (208, 24, 34), (20, 22, 26), "hoops", (244, 246, 250), (208, 24, 34), "br", []),
    (11, "brasileirao", "juventude", "EC Juventude", "JUV", 0.72, (18, 134, 58), (244, 246, 250), "stripes", (244, 246, 250), (18, 134, 58), "br", []),
    (11, "brasileirao", "ceara", "Ceará SC", "CEA", 0.72, (20, 22, 26), (244, 246, 250), "stripes", (244, 246, 250), (20, 22, 26), "br", []),
    (11, "brasileirao", "sport", "Sport Recife", "SPT", 0.72, (208, 24, 34), (20, 22, 26), "hoops", (244, 246, 250), (208, 24, 34), "br", []),
    (11, "brasileirao", "mirassol", "Mirassol FC", "MIR", 0.71, (242, 204, 24), (18, 134, 58), "solid", (244, 246, 250), (242, 204, 24), "br", []),

    # ==================== LIGA PROFESIONAL (league_id = 12, +12 => 14 total) ====================
    (12, "ligaprofesional", "racing", "Racing Club", "RAC", 0.77, (96, 182, 240), (244, 246, 250), "stripes", (22, 42, 86), (96, 182, 240), "ar", []),
    (12, "ligaprofesional", "independiente", "Independiente", "IND", 0.75, (208, 24, 34), (244, 246, 250), "solid", (244, 246, 250), (208, 24, 34), "ar", []),
    (12, "ligaprofesional", "sanlorenzo", "San Lorenzo", "SLO", 0.75, (22, 46, 108), (208, 24, 34), "stripes", (244, 246, 250), (22, 46, 108), "ar", []),
    (12, "ligaprofesional", "estudiantes", "Estudiantes LP", "EST", 0.76, (208, 24, 34), (244, 246, 250), "stripes", (244, 246, 250), (208, 24, 34), "ar", []),
    (12, "ligaprofesional", "velez", "Vélez Sarsfield", "VEL", 0.76, (244, 246, 250), (22, 74, 168), "chest_band", (22, 74, 168), (244, 246, 250), "ar", []),
    (12, "ligaprofesional", "talleres", "Talleres Córdoba", "TAL", 0.75, (22, 52, 128), (244, 246, 250), "stripes", (244, 246, 250), (22, 52, 128), "ar", []),
    (12, "ligaprofesional", "huracan", "CA Huracán", "HUR", 0.74, (244, 246, 250), (208, 24, 34), "solid", (208, 24, 34), (244, 246, 250), "ar", []),
    (12, "ligaprofesional", "lanus", "CA Lanús", "LAN", 0.74, (124, 28, 42), (244, 246, 250), "solid", (244, 246, 250), (124, 28, 42), "ar", []),
    (12, "ligaprofesional", "rosariocentral", "Rosario Central", "ROS", 0.74, (22, 68, 152), (242, 204, 24), "stripes", (244, 246, 250), (22, 68, 152), "ar", []),
    (12, "ligaprofesional", "newells", "Newell's Old Boys", "NOB", 0.73, (208, 24, 34), (20, 22, 26), "parcali", (244, 246, 250), (208, 24, 34), "ar", []),
    (12, "ligaprofesional", "argentinosjrs", "Argentinos Juniors", "ARJ", 0.73, (208, 24, 34), (244, 246, 250), "sash", (244, 246, 250), (208, 24, 34), "ar", []),
    (12, "ligaprofesional", "belgrano", "CA Belgrano", "BEL", 0.72, (96, 182, 240), (244, 246, 250), "solid", (20, 22, 26), (96, 182, 240), "ar", []),

    # ==================== SCOTTISH PREMIERSHIP (league_id = 13, +10 => 12 total) ====================
    (13, "scottishprem", "aberdeen", "Aberdeen FC", "ABE", 0.73, (208, 24, 34), (244, 246, 250), "solid", (20, 22, 26), (208, 24, 34), "sco", []),
    (13, "scottishprem", "hearts", "Heart of Midlothian", "HEA", 0.73, (124, 28, 46), (244, 246, 250), "solid", (244, 246, 250), (124, 28, 46), "sco", []),
    (13, "scottishprem", "hibernian", "Hibernian FC", "HIB", 0.72, (18, 134, 58), (244, 246, 250), "solid", (20, 22, 26), (18, 134, 58), "sco", []),
    (13, "scottishprem", "dundeeutd", "Dundee United", "DUU", 0.71, (238, 108, 22), (20, 22, 26), "solid", (244, 246, 250), (238, 108, 22), "sco", []),
    (13, "scottishprem", "motherwell", "Motherwell FC", "MOT", 0.70, (242, 188, 22), (124, 28, 46), "chest_band", (244, 246, 250), (124, 28, 46), "sco", []),
    (13, "scottishprem", "stmirren", "St Mirren FC", "STM", 0.70, (20, 22, 26), (244, 246, 250), "stripes", (244, 246, 250), (20, 22, 26), "sco", []),
    (13, "scottishprem", "kilmarnock", "Kilmarnock FC", "KIL", 0.70, (22, 74, 168), (244, 246, 250), "stripes", (244, 246, 250), (22, 74, 168), "sco", []),
    (13, "scottishprem", "dundee", "Dundee FC", "DUN", 0.69, (22, 48, 108), (244, 246, 250), "solid", (244, 246, 250), (22, 48, 108), "sco", []),
    (13, "scottishprem", "rosscounty", "Ross County", "ROS", 0.69, (22, 42, 92), (208, 24, 34), "solid", (244, 246, 250), (22, 42, 92), "sco", []),
    (13, "scottishprem", "stjohnstone", "St Johnstone", "STJ", 0.68, (22, 74, 168), (244, 246, 250), "solid", (242, 204, 24), (22, 74, 168), "sco", []),

    # ==================== NATIONAL TEAMS (league_id = 14, +16 => 32 total) ====================
    (14, "nationalteams", "colombia", "Colombia", "COL", 0.82, (244, 204, 22), (22, 68, 152), "solid", (20, 24, 36), (244, 204, 22), "ar", [("Luis", "Díaz", "LM", 29, 0.86, 1.80, 2), ("James", "Rodríguez", "AM", 35, 0.82, 1.80, 2)]),
    (14, "nationalteams", "switzerland", "Switzerland", "SUI", 0.81, (208, 24, 34), (244, 246, 250), "solid", (244, 246, 250), (208, 24, 34), "de", [("Gregor", "Kobel", "GK", 28, 0.87, 1.95, 1), ("Granit", "Xhaka", "CM", 34, 0.85, 1.85, 1)]),
    (14, "nationalteams", "denmark", "Denmark", "DEN", 0.80, (208, 24, 34), (244, 246, 250), "solid", (244, 246, 250), (208, 24, 34), "eu", [("Morten", "Hjulmand", "CM", 27, 0.82, 1.85, 1), ("Rasmus", "Højlund", "CF", 23, 0.81, 1.91, 1)]),
    (14, "nationalteams", "austria", "Austria", "AUT", 0.80, (208, 24, 34), (244, 246, 250), "solid", (20, 24, 32), (88, 198, 212), "de", [("Konrad", "Laimer", "CM", 29, 0.83, 1.80, 1), ("Marcel", "Sabitzer", "CM", 32, 0.82, 1.78, 1)]),
    (14, "nationalteams", "poland", "Poland", "POL", 0.79, (244, 246, 250), (208, 24, 34), "solid", (208, 24, 34), (244, 246, 250), "eu", [("Robert", "Lewandowski", "CF", 38, 0.86, 1.85, 1), ("Piotr", "Zieliński", "CM", 32, 0.82, 1.80, 1)]),
    (14, "nationalteams", "ukraine", "Ukraine", "UKR", 0.79, (244, 204, 22), (22, 86, 178), "solid", (22, 86, 178), (244, 204, 22), "eu", [("Anatoliy", "Trubin", "GK", 25, 0.82, 1.99, 1), ("Georgiy", "Sudakov", "AM", 24, 0.82, 1.77, 1)]),
    (14, "nationalteams", "senegal", "Senegal", "SEN", 0.80, (244, 246, 250), (18, 134, 58), "solid", (18, 134, 58), (242, 204, 24), "af", [("Sadio", "Mané", "LM", 34, 0.83, 1.74, 4), ("Nicolas", "Jackson", "CF", 25, 0.81, 1.87, 4)]),
    (14, "nationalteams", "nigeria", "Nigeria", "NGA", 0.79, (18, 142, 64), (244, 246, 250), "solid", (20, 64, 36), (244, 246, 250), "af", [("Victor", "Osimhen", "CF", 27, 0.87, 1.86, 4), ("Ademola", "Lookman", "LM", 28, 0.84, 1.74, 4)]),
    (14, "nationalteams", "egypt", "Egypt", "EGY", 0.79, (208, 24, 34), (20, 22, 26), "solid", (244, 246, 250), (20, 22, 26), "af", [("Mohamed", "Salah", "RM", 34, 0.89, 1.75, 2), ("Omar", "Marmoush", "CF", 27, 0.84, 1.83, 2)]),
    (14, "nationalteams", "ivorycoast", "Ivory Coast", "CIV", 0.79, (238, 118, 22), (18, 134, 58), "solid", (244, 246, 250), (238, 118, 22), "af", [("Amad", "Diallo", "RM", 24, 0.82, 1.73, 4), ("Evan", "Ndicka", "CB", 27, 0.82, 1.92, 4)]),
    (14, "nationalteams", "southkorea", "South Korea", "KOR", 0.79, (208, 24, 34), (22, 42, 86), "solid", (20, 22, 26), (208, 24, 34), "as", [("Heung-Min", "Son", "LM", 34, 0.85, 1.83, 2), ("Min-Jae", "Kim", "CB", 29, 0.84, 1.90, 2), ("Kang-In", "Lee", "AM", 25, 0.82, 1.74, 2)]),
    (14, "nationalteams", "mexico", "Mexico", "MEX", 0.79, (18, 126, 56), (208, 24, 34), "solid", (244, 246, 250), (18, 126, 56), "ar", [("Edson", "Álvarez", "CM", 28, 0.81, 1.87, 2), ("Santiago", "Giménez", "CF", 25, 0.81, 1.82, 2)]),
    (14, "nationalteams", "norway", "Norway", "NOR", 0.81, (208, 24, 34), (22, 48, 108), "solid", (244, 246, 250), (22, 48, 108), "eu", [("Martin", "Ødegaard", "AM", 27, 0.89, 1.78, 1), ("Erling", "Haaland", "CF", 26, 0.91, 1.95, 1), ("Alexander", "Sørloth", "CF", 30, 0.83, 1.95, 1)]),
    (14, "nationalteams", "sweden", "Sweden", "SWE", 0.80, (244, 204, 22), (22, 86, 178), "solid", (22, 42, 92), (244, 204, 22), "eu", [("Viktor", "Gyökeres", "CF", 28, 0.87, 1.89, 1), ("Alexander", "Isak", "CF", 27, 0.87, 1.92, 3), ("Dejan", "Kulusevski", "RM", 26, 0.84, 1.86, 1)]),
    (14, "nationalteams", "serbia", "Serbia", "SRB", 0.79, (186, 22, 34), (222, 188, 72), "solid", (244, 246, 250), (186, 22, 34), "eu", [("Dušan", "Vlahović", "CF", 26, 0.83, 1.90, 1), ("Sergej", "Milinković-Savić", "CM", 31, 0.83, 1.91, 1)]),
    (14, "nationalteams", "australia", "Australia", "AUS", 0.76, (242, 198, 24), (18, 114, 52), "solid", (20, 48, 42), (242, 198, 24), "as", []),
]


def save_image_as_ktx2(img: Image.Image, out_ktx2: Path) -> None:
    channels, levels = ktx2conv.make_mip_chain(img)
    data = ktx2conv.encode_ktx2(channels, levels)
    ktx2conv.verify_ktx2_bytes(data, levels[0][0], levels[0][1], channels)
    out_ktx2.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_ktx2.with_suffix(".ktx2.tmp")
    tmp.write_bytes(data)
    tmp.replace(out_ktx2)


def generate_squad(slug: str, base_ovr: float, pool_key: str,
                   featured: List[tuple]) -> List[tuple]:
    firsts, lasts, skins = REGIONAL_POOLS[pool_key]
    seed_bytes = hashlib.sha256(slug.encode("utf-8")).digest()
    seed = int.from_bytes(seed_bytes[:4], "little")

    used_roles: Dict[int, tuple] = {}
    used_names = set()
    # Place featured real stars into best matching starter slots first
    for star in featured:
        fn, ln, role, age, ovr, h, sk = star
        used_names.add((fn, ln))
        placed = False
        for i in range(18):
            if i not in used_roles and SLOT_ROLES[i] == role:
                used_roles[i] = star
                placed = True
                break
        if not placed:
            for i in range(18):
                if i not in used_roles:
                    used_roles[i] = star
                    break

    squad: List[tuple] = []
    for slot_idx in range(18):
        if slot_idx in used_roles:
            squad.append(used_roles[slot_idx])
            continue
        role = SLOT_ROLES[slot_idx]
        # Deterministic realistic name that does not collide within squad
        step = slot_idx
        max_tries = len(firsts) * len(lasts) + 32
        while max_tries > 0:
            max_tries -= 1
            fn = firsts[(seed + step * 7) % len(firsts)]
            ln = lasts[(seed // 3 + step * 11 + step // len(firsts)) % len(lasts)]
            if (fn, ln) not in used_names:
                used_names.add((fn, ln))
                break
            step += 1
        tier_delta = 0.015 if slot_idx < 11 else -0.025
        jitter = (((seed + slot_idx * 17) % 7) - 3) * 0.008
        ovr = max(0.56, min(0.92, base_ovr + tier_delta + jitter))
        age = 20 + ((seed + slot_idx * 5) % 14)
        height = 1.90 if role == "GK" else (1.87 if role == "CB" else 1.77 + ((slot_idx * 3) % 11) * 0.01)
        skin = skins[(seed + slot_idx) % len(skins)]
        squad.append((fn, ln, role, age, round(ovr, 3), round(height, 2), skin))
    return squad


def main() -> int:
    con = sqlite3.connect(str(DB_PATH))
    cur = con.cursor()

    # 1. Ensure Trendyol 1. Lig (league id=15) exists with crisp .ktx2 badge
    for lid, cid, lname, logo_rel, c1, c2, badge_txt in EXTRA_LEAGUES:
        cur.execute("DELETE FROM leagues WHERE id = ?", (lid,))
        cur.execute(
            "INSERT INTO leagues (id, country_id, name, logo_url) VALUES (?, ?, ?, ?)",
            (lid, cid, lname, logo_rel),
        )
        # Render badge and encode directly to KTX2
        tmp_badge = ROOT / "tools" / ".tmp_badge.png"
        world_db.draw_league_badge(tmp_badge, badge_txt, c1, c2)
        with Image.open(tmp_badge) as im:
            save_image_as_ktx2(im, DB_DIR / logo_rel)
        tmp_badge.unlink(missing_ok=True)

    # Track slugs cleanly so script is idempotent if re-run
    new_slug_patterns = [f"%/{t[2]}_logo%" for t in NEW_CLUBS]
    for pat in new_slug_patterns:
        rows = cur.execute("SELECT id FROM teams WHERE logo_url LIKE ?", (pat,)).fetchall()
        for (old_tid,) in rows:
            if old_tid > 71:
                cur.execute("DELETE FROM players WHERE team_id = ?", (old_tid,))
                cur.execute("DELETE FROM teams WHERE id = ?", (old_tid,))

    max_tid = int(cur.execute("SELECT COALESCE(MAX(id), 71) FROM teams").fetchone()[0])
    max_pid = int(cur.execute("SELECT COALESCE(MAX(id), 1278) FROM players").fetchone()[0])
    next_tid = max(72, max_tid + 1)
    next_pid = max_pid + 1

    hairs = ["short01", "short02", "medium01", "medium02", "bald", "long01"]
    hcols = ["black", "brown", "darkblonde", "blonde"]

    inserted_teams = 0
    inserted_players = 0

    for (lid, folder, slug, name, short, base_ovr, c1, c2, pattern, ac1, ac2, pool_key, featured) in NEW_CLUBS:
        tid = next_tid
        next_tid += 1

        logo_rel = f"images_teams/{folder}/{slug}_logo.ktx2"
        kit_prefix = f"images_teams/{folder}/{slug}"
        c1_str = f"{c1[0]}, {c1[1]}, {c1[2]}"
        c2_str = f"{c2[0]}, {c2[1]}, {c2[2]}"
        formation = FORM_4231 if (tid % 2 == 0) else FORM_433

        cur.execute(
            "INSERT INTO teams (id, league_id, name, shortname, logo_url, kit_url, "
            "tactics_xml, tactics_factory_xml, formation_xml, formation_factory_xml, color1, color2) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            (tid, lid, name, short, logo_rel, kit_prefix,
             TACTICS_BALANCED, TACTICS_BALANCED, formation, formation, c1_str, c2_str),
        )
        inserted_teams += 1

        # Render crest & kits directly to .ktx2 (reuse existing .ktx2 if already built cleanly)
        logo_out = DB_DIR / logo_rel
        kit1_out = DB_DIR / f"{kit_prefix}_kit_01.ktx2"
        kit2_out = DB_DIR / f"{kit_prefix}_kit_02.ktx2"
        if not (logo_out.exists() and kit1_out.exists() and kit2_out.exists()):
            tmp_crest = ROOT / "tools" / ".tmp_crest.png"
            crest = world_db.draw_shield_crest(tmp_crest, short, c1, c2, pattern)
            if not logo_out.exists():
                save_image_as_ktx2(crest, logo_out)
            tmp_crest.unlink(missing_ok=True)

            home_spec = dict(
                shirt=c1, sec=c2, acc=c2, pattern=pattern,
                collar=c2, cuff=c2, trim=c2,
                shorts=c2 if pattern == "solid" else c1, shorts_stripe=c2,
                socks=c1, socks_top=c2,
            )
            away_spec = dict(
                shirt=ac1, sec=ac2, acc=ac2, pattern="solid",
                collar=ac2, cuff=ac2, trim=ac2,
                shorts=ac1, shorts_stripe=ac2,
                socks=ac1, socks_top=ac2,
            )
            for kidx, kspec in ((1, home_spec), (2, away_spec)):
                kout = DB_DIR / f"{kit_prefix}_kit_0{kidx}.ktx2"
                if not kout.exists():
                    kit_img = kitgen.create_kit_image(kspec, crest, slug)
                    kit_512 = kit_img.resize((512, 512), Image.Resampling.LANCZOS)
                    save_image_as_ktx2(kit_512, kout)

        squad = generate_squad(slug, base_ovr, pool_key, featured)
        for order_idx, (fn, ln, role, age, ovr, height, skin) in enumerate(squad):
            profile_xml, clamped_base = world_db.generate_role_profile_xml(role, ovr)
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
                    next_pid, tid, nat_id, fn, ln, role, age,
                    round(clamped_base, 3), profile_xml, skin, hairstyle, haircolor,
                    height, weight, order_idx, nat_order,
                ),
            )
            next_pid += 1
            inserted_players += 1

    # Bump FC 27 sharpness for flagship clubs (keep IDs unchanged!)
    boost_teams = {
        3: 0.015, 8: 0.015, 9: 0.015, 10: 0.015, 2: 0.015, 4: 0.015,
        14: 0.015, 15: 0.015, 16: 0.012, 17: 0.010, 18: 0.012, 22: 0.015,
    }
    for b_tid, delta in boost_teams.items():
        cur.execute(
            "UPDATE players SET base_stat = MIN(0.95, MAX(base_stat, base_stat + ?)) "
            "WHERE team_id = ? AND base_stat < 0.90",
            (delta, b_tid),
        )

    con.commit()

    # Print final summary
    print(f"Inserted {inserted_teams} new clubs and {inserted_players} players.")
    for lid, name in cur.execute("SELECT id, name FROM leagues ORDER BY id").fetchall():
        cnt = cur.execute("SELECT COUNT(*) FROM teams WHERE league_id = ?", (lid,)).fetchone()[0]
        print(f"  [{lid}] {name}: {cnt} teams")
    print("Total teams:", cur.execute("SELECT COUNT(*) FROM teams").fetchone()[0])
    print("Total players:", cur.execute("SELECT COUNT(*) FROM players").fetchone()[0])
    con.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
