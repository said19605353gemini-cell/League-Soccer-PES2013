#!/usr/bin/env python3
"""Stage League-Soccer runtime assets into a clean virtual-FS root for Emscripten --preload-file."""

import argparse
import json
import os
import shutil
import subprocess
from pathlib import Path


def write_web_football_config(src_cfg: Path, dst_cfg: Path) -> None:
    lines = src_cfg.read_text(encoding="utf-8", errors="ignore").splitlines()
    overrides = {
        "context_x": "1280",
        "context_y": "720",
        "context_fullscreen": "false",
        "graphics3d_renderer": "sokol",
        "graphics3d_frametime_ms": "16",
        "audio_commentary_lang": "en",
    }
    seen = set()
    out_lines = []
    for line in lines:
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            out_lines.append(line)
            continue
        replaced = False
        for key, val in overrides.items():
            if stripped.startswith(f'"{key}"'):
                out_lines.append(f'"{key}" "{val}"')
                seen.add(key)
                replaced = True
                break
        if not replaced:
            out_lines.append(line)
    for key, val in overrides.items():
        if key not in seen:
            out_lines.append(f'"{key}" "{val}"')
    dst_cfg.write_text("\n".join(out_lines) + "\n", encoding="utf-8")


def write_sanitized_online_config(src_path: Path, dst_path: Path) -> None:
    if src_path.exists():
        raw = json.loads(src_path.read_text(encoding="utf-8"))
    else:
        raw = {}
    clean = {
        "game_version": raw.get("game_version") or "0.7.0",
        "firebase_project_id": raw.get("firebase_project_id") or "",
        "firebase_api_key": raw.get("firebase_api_key") or "",
        "signaling_worker_url": raw.get("signaling_worker_url") or os.environ.get("SIGNALING_WORKER_URL", ""),
        "turn_url": raw.get("turn_url") or os.environ.get("TURN_URL", ""),
        "turn_username": raw.get("turn_username") or os.environ.get("TURN_USERNAME", ""),
        "turn_credential": raw.get("turn_credential") or os.environ.get("TURN_CREDENTIAL", ""),
        "udp_port": raw.get("udp_port") or 27450,
    }
    dst_path.write_text(json.dumps(clean, indent=2) + "\n", encoding="utf-8")


def downsample_wavs_with_ffmpeg(commentary_en_dir: Path) -> None:
    if not shutil.which("ffmpeg") or not commentary_en_dir.exists():
        return
    wavs = sorted(commentary_en_dir.rglob("*.wav"))
    print(f"[stage_web_assets] Downsampling {len(wavs)} English commentary WAV files to 16kHz mono...")
    for wav in wavs:
        tmp = wav.with_suffix(".tmp.wav")
        res = subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-i", str(wav), "-ac", "1", "-ar", "16000", str(tmp)],
            check=False,
        )
        if res.returncode == 0 and tmp.exists():
            tmp.replace(wav)
        elif tmp.exists():
            tmp.unlink()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True, help="Output staging root directory")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    data_dir = repo_root / "data"
    out_dir = Path(args.out).resolve()

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    # Copy core directories, skipping Turkish commentary (disabled) and scratch/smoke/orig artifacts
    for sub in ("databases", "locale"):
        shutil.copytree(data_dir / sub, out_dir / sub)

    def ignore_media(_dirpath: str, names: list[str]) -> set[str]:
        skip = set()
        norm = _dirpath.replace("\\", "/").lower()
        if norm.endswith("/sounds/commentary"):
            for n in names:
                if n.lower() == "tr":
                    skip.add(n)
        for n in names:
            ln = n.lower()
            if ln.endswith((".orig", ".bak", ".tmp")):
                skip.add(n)
        return skip

    shutil.copytree(data_dir / "media", out_dir / "media", ignore=ignore_media)

    write_web_football_config(data_dir / "football.config", out_dir / "football.config")
    (out_dir / "data").mkdir(exist_ok=True)
    shutil.copy2(out_dir / "football.config", out_dir / "data" / "football.config")

    online_src = data_dir / "online_config.json"
    if not online_src.exists():
        online_src = data_dir / "online_config.example.json"
    write_sanitized_online_config(online_src, out_dir / "online_config.json")
    shutil.copy2(out_dir / "online_config.json", out_dir / "data" / "online_config.json")

    downsample_wavs_with_ffmpeg(out_dir / "media" / "sounds" / "commentary" / "en")

    total_bytes = sum(p.stat().st_size for p in out_dir.rglob("*") if p.is_file())
    print(f"[stage_web_assets] Staged {out_dir} ({total_bytes / (1024 * 1024):.2f} MB)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
