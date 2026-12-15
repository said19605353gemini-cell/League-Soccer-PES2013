#!/usr/bin/env python3
"""Stage League-Soccer runtime assets into a compact Emscripten virtual-FS root (~35-50 MB)
and a lazy-loaded HTTP audio folder for on-demand streaming during matches.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

KTX2_MAGIC = b"\xABKTX 20\xBB\r\n\x1A\n"


def write_web_football_config(src_cfg: Path, dst_cfg: Path) -> None:
    lines = src_cfg.read_text(encoding="utf-8", errors="ignore").splitlines()
    overrides = {
        "context_x": "1280",
        "context_y": "720",
        "context_fullscreen": "false",
        "graphics3d_renderer": "sokol",
        "graphics_target_fps": "60",
        "graphics3d_frametime_ms": "16",
        "graphics_menu_fps_cap": "0",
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
        "game_version": raw.get("game_version") or "0.8.0",
        "firebase_project_id": raw.get("firebase_project_id") or "",
        "firebase_api_key": raw.get("firebase_api_key") or "",
        "signaling_worker_url": raw.get("signaling_worker_url") or os.environ.get("SIGNALING_WORKER_URL", ""),
        "turn_url": raw.get("turn_url") or os.environ.get("TURN_URL", ""),
        "turn_username": raw.get("turn_username") or os.environ.get("TURN_USERNAME", ""),
        "turn_credential": raw.get("turn_credential") or os.environ.get("TURN_CREDENTIAL", ""),
        "udp_port": raw.get("udp_port") or 27450,
    }
    dst_path.write_text(json.dumps(clean, indent=2) + "\n", encoding="utf-8")


def compress_menu_music_for_web(sounds_dir: Path) -> None:
    if not shutil.which("ffmpeg") or not sounds_dir.exists():
        return
    tracks = list(sounds_dir.glob("menu_track_*.wav")) + list(sounds_dir.glob("menu_bgm.wav"))
    if not tracks:
        return
    print(f"[stage_web_assets] Compressing {len(tracks)} menu music tracks to 64kbps MP3...")
    for wav in tracks:
        mp3 = wav.with_suffix(".mp3")
        res = subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-i", str(wav), "-ac", "1", "-ar", "32000", "-b:a", "64k", str(mp3)],
            check=False,
        )
        if res.returncode == 0 and mp3.exists() and mp3.stat().st_size > 1000:
            wav.unlink()


def decode_uncompressed_or_zlib_ktx2_mip0(ktx_path: Path):
    """Return (PIL.Image, vkFormat, width, height) for RGBA8/RGB8 KTX2 files."""
    from PIL import Image

    data = ktx_path.read_bytes()
    if len(data) < 104 or data[:12] != KTX2_MAGIC:
        return None
    vk_fmt, type_sz, width, height, _depth, _layers, faces, levels, scheme = struct.unpack_from(
        "<9I", data, 12
    )
    if type_sz != 1 or faces != 1 or width == 0 or height == 0:
        return None
    if vk_fmt in (23, 29):
        ch = 3
        mode = "RGB"
    elif vk_fmt in (37, 43):
        ch = 4
        mode = "RGBA"
    else:
        # Already BasisU/UASTC or GPU compressed
        return None

    lvl0_off, lvl0_len, lvl0_uncomp = struct.unpack_from("<3Q", data, 80)
    expected = width * height * ch
    if lvl0_uncomp != expected or lvl0_off + lvl0_len > len(data):
        return None
    payload = data[lvl0_off : lvl0_off + lvl0_len]
    if scheme == 0:
        raw = payload
    elif scheme == 3:
        raw = zlib.decompress(payload)
    else:
        return None
    if len(raw) != expected:
        return None
    img = Image.frombytes(mode, (width, height), raw)
    return img, vk_fmt, width, height


def optimize_ktx2_for_web(media_dir: Path) -> None:
    try:
        from PIL import Image  # noqa: F401
    except ImportError:
        print("[stage_web_assets] PIL not found; skipping KTX2 web transcode.")
        return

    toktx_bin = shutil.which("toktx")
    ktx_bin = shutil.which("ktx")
    if not toktx_bin and not ktx_bin:
        print("[stage_web_assets] toktx/ktx CLI not found; skipping BasisLZ compression.")
        return

    ktx_files = sorted(media_dir.rglob("*.ktx2"))
    print(f"[stage_web_assets] Compressing {len(ktx_files)} KTX2 textures to BasisLZ for Web...")
    tmp_root = Path(tempfile.mkdtemp(prefix="gf_web_ktx_"))

    def convert_one(ktx_path: Path) -> tuple[int, int]:
        orig_sz = ktx_path.stat().st_size
        rel = ktx_path.relative_to(media_dir).as_posix().lower()
        # Keep small helper textures untouched unless huge
        if orig_sz < 40 * 1024 and not rel.startswith("menu/"):
            return orig_sz, orig_sz
        decoded = decode_uncompressed_or_zlib_ktx2_mip0(ktx_path)
        if decoded is None:
            return orig_sz, orig_sz
        img, _fmt, w, h = decoded

        # Web resolution caps keep HUD razor-sharp while slashing VRAM/download
        max_dim = 512
        if rel.startswith("menu/backgrounds/") or rel.startswith("menu/main/"):
            max_dim = 1024
        elif rel.startswith("menu/controller/"):
            max_dim = 768
        elif "pitch" in rel or "crowd" in rel or "sky" in rel:
            max_dim = 512
        if max(w, h) > max_dim:
            scale = max_dim / float(max(w, h))
            img = img.resize(
                (max(1, int(round(w * scale))), max(1, int(round(h * scale)))),
                resample=3,  # LANCZOS / BICUBIC
            )

        png_path = tmp_root / (rel.replace("/", "_") + ".png")
        out_ktx = tmp_root / (rel.replace("/", "_") + ".ktx2")
        img.save(png_path, format="PNG")

        if toktx_bin:
            cmd = [
                toktx_bin,
                "--t2",
                "--bcmp",
                "--qlevel",
                "140",
                "--genmipmap",
                str(out_ktx),
                str(png_path),
            ]
        else:
            cmd = [
                ktx_bin,
                "create",
                "--format",
                "R8G8B8A8_UNORM" if img.mode == "RGBA" else "R8G8B8_UNORM",
                "--encode",
                "basis-lz",
                "--qlevel",
                "140",
                "--generate-mipmaps",
                str(png_path),
                str(out_ktx),
            ]
        res = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        if res.returncode == 0 and out_ktx.exists() and 0 < out_ktx.stat().st_size < orig_sz:
            shutil.copy2(out_ktx, ktx_path)
            return orig_sz, out_ktx.stat().st_size
        return orig_sz, orig_sz

    try:
        with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 4)) as ex:
            results = list(ex.map(convert_one, ktx_files))
        before = sum(b for b, _ in results)
        after = sum(a for _, a in results)
        print(
            f"[stage_web_assets] KTX2 Web compression: {before / (1024*1024):.2f} MB -> {after / (1024*1024):.2f} MB"
        )
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)


def split_lazy_audio(media_dir: Path, lazy_root: Path) -> None:
    """Move commentary, chants, and goal_music out of initial preload into HTTP lazy-load dir."""
    lazy_sounds = lazy_root / "media" / "sounds"
    if lazy_root.exists():
        shutil.rmtree(lazy_root)
    lazy_sounds.mkdir(parents=True, exist_ok=True)

    sounds_dir = media_dir / "sounds"
    for sub in ("commentary", "chants"):
        src = sounds_dir / sub
        if src.exists():
            shutil.move(str(src), str(lazy_sounds / sub))

    # Move only .mp3 goal music to lazy folder and drop bulky redundant .wav twins from web
    gm_src = sounds_dir / "goal_music"
    if gm_src.exists():
        gm_dst = lazy_sounds / "goal_music"
        gm_dst.mkdir(parents=True, exist_ok=True)
        for p in gm_src.iterdir():
            if p.is_file() and p.suffix.lower() == ".mp3":
                shutil.move(str(p), str(gm_dst / p.name))
        shutil.rmtree(gm_src, ignore_errors=True)

    # Write manifest of available lazy audio files into preloaded media/sounds so Web
    # never issues XHR requests that 404 for absent player/club clips.
    manifest_paths = sorted(
        p.relative_to(lazy_root).as_posix()
        for p in lazy_root.rglob("*")
        if p.is_file()
    )
    sounds_dir.mkdir(parents=True, exist_ok=True)
    (sounds_dir / "web_audio_manifest.txt").write_text(
        "\n".join(manifest_paths) + ("\n" if manifest_paths else ""),
        encoding="utf-8",
    )
    print(f"[stage_web_assets] Indexed {len(manifest_paths)} lazy audio files into web_audio_manifest.txt")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True, help="Output staging root directory")
    parser.add_argument(
        "--lazy-audio-out",
        default="",
        help="Optional output directory for lazy-loaded Web audio (default: <out>/../web_lazy_audio)",
    )
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    data_dir = repo_root / "data"
    out_dir = Path(args.out).resolve()
    lazy_dir = (
        Path(args.lazy_audio_out).resolve()
        if args.lazy_audio_out
        else (out_dir.parent / "web_lazy_audio")
    )

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    for sub in ("databases", "locale", "ui"):
        src_sub = data_dir / sub
        if src_sub.exists():
            shutil.copytree(src_sub, out_dir / sub)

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
    if (out_dir / "ui").exists():
        shutil.copytree(out_dir / "ui", out_dir / "data" / "ui", dirs_exist_ok=True)
    shutil.copy2(out_dir / "football.config", out_dir / "data" / "football.config")

    online_src = data_dir / "online_config.json"
    if not online_src.exists():
        online_src = data_dir / "online_config.example.json"
    write_sanitized_online_config(online_src, out_dir / "online_config.json")
    shutil.copy2(out_dir / "online_config.json", out_dir / "data" / "online_config.json")

    split_lazy_audio(out_dir / "media", lazy_dir)
    compress_menu_music_for_web(out_dir / "media" / "sounds")
    optimize_ktx2_for_web(out_dir / "media")

    preload_mb = sum(p.stat().st_size for p in out_dir.rglob("*") if p.is_file()) / (1024 * 1024)
    lazy_mb = sum(p.stat().st_size for p in lazy_dir.rglob("*") if p.is_file()) / (1024 * 1024)
    print(f"[stage_web_assets] Preload root {out_dir}: {preload_mb:.2f} MB | Lazy audio {lazy_dir}: {lazy_mb:.2f} MB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
