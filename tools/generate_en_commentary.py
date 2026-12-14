#!/usr/bin/env python3
"""Generate fresh English-only broadcast commentary (MP3 via edge-tts) for League Soccer.

Includes:
- Lead Play-by-Play commentator (en-GB-RyanNeural) & Co-Commentator/Analyst (en-GB-ThomasNeural)
- Core match event lines & tactical duo reactions
- Club-specific lines for: Fenerbahce, Real Madrid, FC Barcelona, Galatasaray
- Individual player name callouts & excited goal calls for all 4 club squads
"""

import asyncio
import sqlite3
import sys
from pathlib import Path

import edge_tts

REPO_ROOT = Path(__file__).resolve().parent.parent
OUT_DIR = REPO_ROOT / "data" / "media" / "sounds" / "commentary" / "en"
DB_PATH = REPO_ROOT / "data" / "databases" / "default" / "database.sqlite"

VOICE_PBP = "en-GB-RyanNeural"
VOICE_ANALYST = "en-GB-ThomasNeural"

TARGET_TEAMS = {
    3: "FC Barcelona",
    8: "Real Madrid",
    14: "Galatasaray",
    15: "Fenerbahce",
}

EVENT_CLIPS = [
    # Kickoff
    ("kickoff_01", VOICE_PBP, "+4%", "The referee blows the whistle, and we are underway!"),
    ("kickoff_02", VOICE_PBP, "+4%", "Ninety minutes of high-stakes football ahead, kickoff!"),
    ("kickoff_03", VOICE_PBP, "+4%", "A brilliant atmosphere inside the ground as the match gets underway!"),
    # Goals
    ("goal_01", VOICE_PBP, "+10%", "Goal! What an extraordinary finish into the back of the net!"),
    ("goal_02", VOICE_PBP, "+10%", "He's buried it! Brilliant strike, and the stadium erupts!"),
    ("goal_03", VOICE_PBP, "+10%", "Goal! Unstoppable! There was no chance for the keeper there!"),
    ("goal_04", VOICE_PBP, "+10%", "In it goes! Clinical finishing right when it mattered most!"),
    ("own_goal_01", VOICE_PBP, "+4%", "Oh, disaster at the back! That has deflected into his own net!"),
    ("equalizer_01", VOICE_PBP, "+10%", "They're level! An immediate response brings this match right back to life!"),
    ("equalizer_02", VOICE_PBP, "+10%", "It's an equalizer! All square once again!"),
    ("go_ahead_01", VOICE_PBP, "+10%", "They take the lead! A huge goal that turns the tie in their favor!"),
    ("go_ahead_02", VOICE_PBP, "+10%", "In front now! What a moment in this contest!"),
    # Shots
    ("shot_01", VOICE_PBP, "+8%", "Let's fly from distance!"),
    ("shot_02", VOICE_PBP, "+8%", "Hits it cleanly toward goal!"),
    ("shot_03", VOICE_PBP, "+8%", "Tries his luck with a fierce effort!"),
    ("good_shot_01", VOICE_PBP, "+9%", "Oh, what a venomous strike, dipped right at the last second!"),
    ("good_shot_02", VOICE_PBP, "+9%", "A curling effort! Real pace and bend on that shot!"),
    ("good_shot_03", VOICE_PBP, "+9%", "Lashes it toward the top corner!"),
    ("good_shot_04", VOICE_PBP, "+9%", "Thunderous connection, testing the goalkeeper!"),
    ("long_shot_01", VOICE_PBP, "+8%", "From thirty yards out, what a hit!"),
    ("long_shot_02", VOICE_PBP, "+8%", "Audacious long-range effort!"),
    ("close_miss_01", VOICE_PBP, "+7%", "Just wide of the upright! Inches away from a sensational goal!"),
    ("close_miss_02", VOICE_PBP, "+7%", "Whistles just past the post! Breathless stuff!"),
    ("close_miss_03", VOICE_PBP, "+7%", "Inches over the crossbar, the keeper could only watch!"),
    # Saves & Woodwork
    ("save_01", VOICE_PBP, "+9%", "Magnificent save! Strong hands to push it clear!"),
    ("save_02", VOICE_PBP, "+9%", "What a reflex stop by the goalkeeper!"),
    ("save_03", VOICE_PBP, "+9%", "Full stretch! Somehow he fingertips it away from danger!"),
    ("save_04", VOICE_PBP, "+9%", "Brilliant goalkeeping! Denied from point-blank range!"),
    ("post_01", VOICE_PBP, "+10%", "Off the woodwork! Oh, so close!"),
    ("post_02", VOICE_PBP, "+10%", "Smacks against the crossbar! Still alive here!"),
    # Build up & Defense
    ("attack_01", VOICE_PBP, "+5%", "Building forward with real pace and purpose now."),
    ("attack_02", VOICE_PBP, "+5%", "Stretching the back line down the flank."),
    ("counter_01", VOICE_PBP, "+8%", "Lightning counter-attack! Acres of space opening up ahead!"),
    ("counter_02", VOICE_PBP, "+8%", "Breakaway at full speed, defenders scrambling back!"),
    ("danger_box_01", VOICE_PBP, "+7%", "Inside the penalty box, real danger here!"),
    ("danger_box_02", VOICE_PBP, "+7%", "Tight inside the area, looking for half a yard of space!"),
    ("good_pass_01", VOICE_PBP, "+4%", "Incisive pass, splits the midfield cleanly."),
    ("good_pass_02", VOICE_PBP, "+4%", "Lovely threaded ball in behind!"),
    ("cross_01", VOICE_PBP, "+6%", "Whipped cross into the six-yard box!"),
    ("cross_02", VOICE_PBP, "+6%", "Delivered deep toward the far post!"),
    ("tackle_01", VOICE_PBP, "+6%", "Superb sliding challenge, timed to perfection!"),
    ("tackle_02", VOICE_PBP, "+5%", "Strong interception breaks up the move."),
    # Set pieces, Discipline, Periods
    ("foul_01", VOICE_PBP, "+3%", "Clumsy challenge, and the referee blows for a free kick."),
    ("freekick_01", VOICE_PBP, "+4%", "Dangerous free kick position right outside the box."),
    ("freekick_02", VOICE_PBP, "+4%", "Set-piece specialists lining this one up."),
    ("yellow_card_01", VOICE_PBP, "+4%", "Yellow card shown! No complaints about that caution."),
    ("red_card_01", VOICE_PBP, "+8%", "Red card! Sent off! Huge moment in this match!"),
    ("corner_01", VOICE_PBP, "+4%", "Corner kick swung in, tall defenders coming forward."),
    ("offside_01", VOICE_PBP, "+2%", "Flag goes up on the far side, caught just offside."),
    ("halftime_01", VOICE_PBP, "+2%", "There goes the halftime whistle after an absorbing first forty-five!"),
    ("secondhalf_01", VOICE_PBP, "+4%", "Back underway for the second half!"),
    ("fulltime_01", VOICE_PBP, "+4%", "The final whistle blows! What a contest we've witnessed tonight!"),
    ("late_drama_01", VOICE_PBP, "+7%", "Into the closing minutes now, every touch carries immense tension!"),
    ("dominant_01", VOICE_PBP, "+3%", "Complete control right now, dictating the tempo all over the pitch."),
    ("midfield_01", VOICE_PBP, "+2%", "Real battle for territory in central midfield."),
    ("ambient_01", VOICE_PBP, "+2%", "Both sides searching for that crucial opening."),
    ("ambient_02", VOICE_PBP, "+2%", "Crisp one-touch passing as the tempo keeps rising."),
    ("ambient_03", VOICE_PBP, "+2%", "Supporters in full voice under the stadium lights!"),
    # Analyst Co-Commentator
    ("analyst_goal_01", VOICE_ANALYST, "+3%", "Look at the composure in the box, the keeper never had a chance."),
    ("analyst_goal_02", VOICE_ANALYST, "+3%", "Brilliant movement off the ball created that entire opening."),
    ("analyst_goal_03", VOICE_ANALYST, "+3%", "You won't see a cleaner strike than that all season."),
    ("analyst_save_01", VOICE_ANALYST, "+3%", "Top-class positioning and lightning-quick wrists from the keeper."),
    ("analyst_save_02", VOICE_ANALYST, "+3%", "He saw that late through the crowd of bodies, tremendous stop."),
    ("analyst_post_01", VOICE_ANALYST, "+3%", "Just a fraction to the left and the net would still be rippling."),
    ("analyst_miss_01", VOICE_ANALYST, "+2%", "Right idea, great technique, only missing by a whisker."),
    ("analyst_card_01", VOICE_ANALYST, "+2%", "He'll have to walk a tightrope now for the remainder of the match."),
    ("analyst_counter_01", VOICE_ANALYST, "+3%", "The transition speed from defense to attack is breathtaking."),
    ("analyst_late_01", VOICE_ANALYST, "+3%", "Legs are tiring, spaces are opening, anything could happen here!"),
    ("analyst_banter_01", VOICE_ANALYST, "+1%", "Tactically, both managers are asking a lot of their wingers today."),
    ("analyst_banter_02", VOICE_ANALYST, "+1%", "The crowd's energy is lifting every sprint out on the grass."),
    # Club-Specific Lines (4 Clubs)
    ("club_fb_kickoff", VOICE_PBP, "+5%", "Fenerbahce kick things off in front of an electric Kadikoy atmosphere!"),
    ("club_fb_goal_01", VOICE_PBP, "+10%", "Goal for Fenerbahce! The Yellow Canaries soar ahead!"),
    ("club_fb_goal_02", VOICE_PBP, "+10%", "Fenerbahce score! Deafening roar from the supporters!"),
    ("club_fb_attack", VOICE_PBP, "+6%", "Fenerbahce surging forward in waves now!"),
    ("club_fb_ambient", VOICE_ANALYST, "+2%", "Fenerbahce pressing high up the pitch with tremendous intensity."),
    ("club_rm_kickoff", VOICE_PBP, "+5%", "Real Madrid get us underway, looking to stamp their authority early!"),
    ("club_rm_goal_01", VOICE_PBP, "+10%", "Goal for Real Madrid! Los Blancos strike with pure European class!"),
    ("club_rm_goal_02", VOICE_PBP, "+10%", "Real Madrid find the breakthrough! Ruthless finishing!"),
    ("club_rm_attack", VOICE_PBP, "+6%", "Real Madrid breaking at blistering pace!"),
    ("club_rm_ambient", VOICE_ANALYST, "+2%", "Real Madrid always look so lethal the moment space opens on the counter."),
    ("club_barca_kickoff", VOICE_PBP, "+5%", "FC Barcelona begin possession, setting their trademark rhythm early!"),
    ("club_barca_goal_01", VOICE_PBP, "+10%", "Goal for Barcelona! Glorious Blaugrana football carved right through them!"),
    ("club_barca_goal_02", VOICE_PBP, "+10%", "Barca score! Mesmerizing passing capped off with a clinical finish!"),
    ("club_barca_attack", VOICE_PBP, "+6%", "Barcelona probing on the edge of the area with silky combinations!"),
    ("club_barca_ambient", VOICE_ANALYST, "+2%", "Barcelona's ball circulation keeps pulling defenders out of position."),
    ("club_gs_kickoff", VOICE_PBP, "+5%", "Galatasaray start strong under a thunderous roar from the stands!"),
    ("club_gs_goal_01", VOICE_PBP, "+10%", "Goal for Galatasaray! The Lions strike cleanly into the corner!"),
    ("club_gs_goal_02", VOICE_PBP, "+10%", "Galatasaray score! Wild celebrations erupt around the ground!"),
    ("club_gs_attack", VOICE_PBP, "+6%", "Galatasaray charging down the wing looking for the decisive ball!"),
    ("club_gs_ambient", VOICE_ANALYST, "+2%", "Galatasaray are feeding off every tackle and every chant tonight."),
]

PRONOUNCED_OVERRIDES = {
    "Joan García": "Joan Garcia",
    "Pau Cubarsí": "Pau Cubarsi",
    "Ronald Araújo": "Ronald Araujo",
    "Jules Koundé": "Jules Kounde",
    "Wojciech Szczęsny": "Voy-check Shesny",
    "João Cancelo": "Joao Cancelo",
    "Marc Casadó": "Marc Casado",
    "Fermín López": "Fermin Lopez",
    "Aurélien Tchouaméni": "O-re-lien Choo-a-meni",
    "Vinícius Júnior": "Vinicius Junior",
    "Arda Güler": "Arda Guler",
    "Kylian Mbappé": "Kylian Mbappe",
    "Éder Militão": "Eder Militao",
    "Antonio Rüdiger": "Antonio Rudiger",
    "Uğurcan Çakır": "Oor-jan Cha-kur",
    "Eren Elmalı": "Eren El-ma-li",
    "Abdülkerim Bardakcı": "Abdul-kerim Bar-dak-ji",
    "Davinson Sánchez": "Davinson Sanchez",
    "Barış Alper Yılmaz": "Ba-rish Alper Yil-maz",
    "İlkay Gündoğan": "Ilkay Gun-do-an",
    "Leroy Sané": "Leroy Sane",
    "Günay Güvenç": "Gu-nay Gu-vench",
    "Dominik Livaković": "Dominik Liva-ko-vich",
    "Milan Škriniar": "Milan Shkriniar",
    "Çağlar Söyüncü": "Cha-lar So-yun-ju",
    "Mert Müldür": "Mert Mul-dur",
    "Kerem Aktürkoğlu": "Kerem Ak-turk-o-lu",
    "İrfan Can Eğribayat": "Irfan Jan E-ri-ba-yat",
    "Diego Carlos": "Diego Carlos",
    "Rodrigo Becão": "Rodrigo Be-cao",
    "İsmail Yüksek": "Ismail Yuk-sek",
    "Sebastian Szymański": "Sebastian Shi-man-ski",
    "İrfan Can Kahveci": "Irfan Jan Kah-ve-ji",
}


async def synth_one(sem: asyncio.Semaphore, text: str, voice: str, rate: str, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    async with sem:
        for attempt in range(3):
            try:
                comm = edge_tts.Communicate(text, voice=voice, rate=rate)
                await comm.save(str(dest))
                if dest.exists() and dest.stat().st_size > 512:
                    return
            except Exception as exc:
                if attempt == 2:
                    raise RuntimeError(f"Failed TTS {dest.name}: {exc}") from exc
                await asyncio.sleep(0.8 * (attempt + 1))


async def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    (OUT_DIR / "players").mkdir(exist_ok=True)
    (OUT_DIR / "players_goal").mkdir(exist_ok=True)

    sem = asyncio.Semaphore(6)
    tasks = []

    for name, voice, rate, text in EVENT_CLIPS:
        tasks.append(synth_one(sem, text, voice, rate, OUT_DIR / f"{name}.mp3"))

    conn = sqlite3.connect(str(DB_PATH))
    cur = conn.cursor()
    player_count = 0
    for tid, tname in TARGET_TEAMS.items():
        rows = cur.execute(
            "SELECT id, firstname, lastname FROM players WHERE team_id=? ORDER BY id",
            (tid,),
        ).fetchall()
        for idx, (pid, fn, ln) in enumerate(rows):
            full = f"{fn or ''} {ln or ''}".strip()
            spoken = PRONOUNCED_OVERRIDES.get(full, full)
            short_name = spoken.split()[-1] if len(spoken.split()) > 1 else spoken
            p_variants = [
                f"{spoken}, on the ball!",
                f"{short_name} takes control.",
                f"Look at {spoken} here!",
                f"Ball moves smoothly to {short_name}.",
            ]
            g_variants = [
                f"Goal! {spoken} fires it into the net!",
                f"{spoken}! What a sensational finish!",
                f"It's a goal by {spoken}! Brilliant strike!",
            ]
            tasks.append(
                synth_one(
                    sem,
                    p_variants[idx % len(p_variants)],
                    VOICE_PBP,
                    "+6%",
                    OUT_DIR / "players" / f"p_{pid}.mp3",
                )
            )
            tasks.append(
                synth_one(
                    sem,
                    g_variants[idx % len(g_variants)],
                    VOICE_PBP,
                    "+11%",
                    OUT_DIR / "players_goal" / f"p_{pid}_goal.mp3",
                )
            )
            player_count += 1
    conn.close()

    print(f"[commentary] Synthesizing {len(tasks)} English clips ({player_count} players across 4 clubs)...")
    await asyncio.gather(*tasks)

    mp3s = list(OUT_DIR.rglob("*.mp3"))
    total_mb = sum(p.stat().st_size for p in mp3s) / (1024 * 1024)
    print(f"[commentary] Generated {len(mp3s)} MP3 files ({total_mb:.2f} MB) in {OUT_DIR}")
    return 0


if __name__ == "__main__":
    raise SystemExit(asyncio.run(main()))
