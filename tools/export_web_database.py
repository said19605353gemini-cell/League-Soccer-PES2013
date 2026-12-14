#!/usr/bin/env python3
"""
Export compact team/league/player JSON (web/data/teams.json) from database.sqlite
for the browser-playable League-Soccer PES 2013 Web Edition.
"""

from __future__ import annotations

import json
import sqlite3
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DB_PATH = ROOT / "data" / "databases" / "default" / "database.sqlite"
OUT_PATH = ROOT / "web" / "classic" / "data" / "teams.json"


def parse_rgb(raw: str, fallback: str) -> str:
    if not raw:
        return fallback
    parts = [p.strip() for p in raw.split(",")]
    if len(parts) < 3:
        return fallback
    try:
        r = max(0, min(255, int(float(parts[0]))))
        g = max(0, min(255, int(float(parts[1]))))
        b = max(0, min(255, int(float(parts[2]))))
        return f"#{r:02x}{g:02x}{b:02x}"
    except ValueError:
        return fallback


def export() -> None:
    con = sqlite3.connect(str(DB_PATH))
    con.row_factory = sqlite3.Row
    cur = con.cursor()

    leagues = [
        {
            "id": int(r["id"]),
            "name": str(r["name"]),
        }
        for r in cur.execute("SELECT id, name FROM leagues ORDER BY id").fetchall()
    ]

    team_rows = cur.execute(
        "SELECT id, league_id, name, shortname, color1, color2 FROM teams ORDER BY league_id, name"
    ).fetchall()

    teams = []
    for t in team_rows:
        tid = int(t["id"])
        players_rows = cur.execute(
            "SELECT firstname, lastname, role, base_stat, formationorder "
            "FROM players WHERE team_id = ? "
            "ORDER BY CASE WHEN formationorder BETWEEN 0 AND 10 THEN 0 ELSE 1 END, "
            "formationorder ASC, base_stat DESC LIMIT 11",
            (tid,),
        ).fetchall()
        if not players_rows:
            continue

        roster = []
        stat_sum = 0.0
        for p in players_rows:
            fn = (p["firstname"] or "").strip()
            ln = (p["lastname"] or "").strip()
            full_name = (f"{fn} {ln}").strip() or ln or fn or "Player"
            ovr = max(55, min(99, int(round(52.0 + float(p["base_stat"] or 0.72) * 46.0))))
            stat_sum += ovr
            roster.append({
                "name": full_name,
                "short": ln or fn or "Player",
                "role": str(p["role"] or "CM").split(",")[0].strip(),
                "ovr": ovr,
            })

        avg_ovr = int(round(stat_sum / max(1, len(roster))))
        teams.append({
            "id": tid,
            "league_id": int(t["league_id"]),
            "name": str(t["name"]),
            "short": str(t["shortname"] or str(t["name"])[:3].upper()),
            "c1": parse_rgb(str(t["color1"] or ""), "#1a4fd6"),
            "c2": parse_rgb(str(t["color2"] or ""), "#f4f6fa"),
            "ovr": avg_ovr,
            "xi": roster,
        })

    con.close()
    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    payload = {"version": "0.7.0", "leagues": leagues, "teams": teams}
    OUT_PATH.write_text(json.dumps(payload, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    print(f"Exported {len(leagues)} leagues and {len(teams)} teams to {OUT_PATH} ({OUT_PATH.stat().st_size} bytes)")


if __name__ == "__main__":
    export()
