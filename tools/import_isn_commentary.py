#!/usr/bin/env python3
"""Import and decode CRI ADX English commentary from PES 2013 ISN PATCH 26
(dt00_e.img) into normalized 16-bit PCM WAV files for League-Soccer.
"""

from __future__ import annotations

import json
import math
import os
import struct
import sys
import wave
from pathlib import Path
from typing import Dict, List, Optional, Tuple

DEFAULT_ISN_DT00_E = Path(
    r"C:\Users\SaidNurs\Downloads\Compressed\ISN_PATCH_26_-_WINTER_-_MINI"
    r"\ISN PATCH 26 - WINTER - MINI\DATABASE ISN PATCH 26\kitserver13"
    r"\ISN PATCH 26\img\dt00_e.img"
)
REPO_ROOT = Path(__file__).resolve().parent.parent
OUT_EN_DIR = REPO_ROOT / "data" / "media" / "sounds" / "commentary" / "en"


def decode_adx_bytes(data: bytes) -> Optional[Tuple[int, List[int]]]:
    """Decode CRI ADX v3/v4 4-bit ADPCM data into mono 16-bit PCM samples."""
    if len(data) < 24 or data[0] != 0x80 or data[1] != 0x00:
        return None
    data_off = struct.unpack(">H", data[2:4])[0] + 4
    enc, blk_sz, bps, ch, sr, total_samples, cutoff, ver, _flags = struct.unpack(
        ">BBBBIIHBB", data[4:20]
    )
    if enc not in (3, 4) or blk_sz < 3 or bps != 4 or ch < 1 or ch > 2:
        return None
    if sr < 8000 or sr > 96000 or total_samples == 0:
        return None

    a = math.sqrt(2.0) - math.cos(2.0 * math.pi * cutoff / float(sr))
    b = math.sqrt(2.0) - 1.0
    c = (a - math.sqrt(max(0.0, (a + b) * (a - b)))) / b
    coef1 = 2.0 * c
    coef2 = -(c * c)

    s1 = [0.0] * ch
    s2 = [0.0] * ch
    out_ch: List[List[int]] = [[] for _ in range(ch)]
    pos = data_off

    while pos + blk_sz * ch <= len(data) and len(out_ch[0]) < total_samples:
        for ci in range(ch):
            blk = data[pos : pos + blk_sz]
            pos += blk_sz
            if ver == 4:
                scale = (struct.unpack(">H", blk[0:2])[0] & 0x1FFF) + 1
            else:
                scale = struct.unpack(">h", blk[0:2])[0]
            for byte_val in blk[2:]:
                for nib in ((byte_val >> 4) & 0xF, byte_val & 0xF):
                    if nib >= 8:
                        nib -= 16
                    sample = coef1 * s1[ci] + coef2 * s2[ci] + float(nib * scale)
                    if sample > 32767.0:
                        sample = 32767.0
                    elif sample < -32768.0:
                        sample = -32768.0
                    s2[ci] = s1[ci]
                    s1[ci] = sample
                    out_ch[ci].append(int(round(sample)))

    if ch == 2 and len(out_ch[1]) == len(out_ch[0]):
        mono = [(a_s + b_s) // 2 for a_s, b_s in zip(out_ch[0], out_ch[1])]
    else:
        mono = out_ch[0]
    return sr, mono[:total_samples]


def normalize_and_write_wav(samples: List[int], sr: int, out_path: Path) -> float:
    """Normalize speech level gently, apply edge fades, and write mono 16-bit WAV."""
    if not samples:
        raise ValueError(f"Empty decoded sample buffer for {out_path}")
    peak = max(1, max(abs(s) for s in samples))
    gain = min(2.2, 26500.0 / float(peak))
    fade_len = min(int(sr * 0.012), len(samples) // 6)
    pcm = bytearray(len(samples) * 2)
    for i, s in enumerate(samples):
        f = 1.0
        if fade_len > 0:
            if i < fade_len:
                f = float(i) / float(fade_len)
            elif i >= len(samples) - fade_len:
                f = float(len(samples) - 1 - i) / float(fade_len)
        val = int(round(s * gain * f))
        if val > 32767:
            val = 32767
        elif val < -32768:
            val = -32768
        struct.pack_into("<h", pcm, i * 2, val)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(out_path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(bytes(pcm))
    return float(len(samples)) / float(sr)


def build_index(src_dir: Path) -> Dict[int, Tuple[Path, int, float]]:
    """Index unique PES 2013 commentary files by ID, deduplicating .adx/.bin pairs."""
    indexed: Dict[int, Tuple[Path, int, float]] = {}
    for entry in sorted(src_dir.iterdir()):
        if not entry.name.startswith("unnamed_"):
            continue
        stem, ext = os.path.splitext(entry.name)
        if ext.lower() not in (".adx", ".bin"):
            continue
        try:
            fid = int(stem.split("_")[1])
        except (IndexError, ValueError):
            continue
        if fid in indexed and ext.lower() != ".adx":
            continue
        with open(entry, "rb") as fh:
            hdr = fh.read(20)
        if len(hdr) < 16 or hdr[0] != 0x80 or hdr[1] != 0x00:
            continue
        sr = struct.unpack(">I", hdr[8:12])[0]
        ns = struct.unpack(">I", hdr[12:16])[0]
        if sr < 8000 or ns == 0:
            continue
        indexed[fid] = (entry, sr, float(ns) / float(sr))
    return indexed


def pick_best(
    indexed: Dict[int, Tuple[Path, int, float]],
    id_ranges: List[Tuple[int, int]],
    count: int,
    min_dur: float,
    max_dur: float,
    used: set,
) -> List[int]:
    """Select distinct high-quality English clips within PES commentary phrase blocks."""
    cands: List[int] = []
    for lo, hi in id_ranges:
        for fid in range(lo, hi + 1):
            if fid in used or fid not in indexed:
                continue
            _, _, dur = indexed[fid]
            if min_dur <= dur <= max_dur:
                cands.append(fid)
    # Spread picks evenly across available candidates so clips are varied.
    if len(cands) < count:
        for lo, hi in id_ranges:
            for fid in range(lo, hi + 1):
                if fid not in used and fid in indexed and fid not in cands:
                    cands.append(fid)
    selected: List[int] = []
    if cands:
        step = max(1, len(cands) // max(1, count))
        for i in range(0, len(cands), step):
            fid = cands[i]
            used.add(fid)
            selected.append(fid)
            if len(selected) >= count:
                break
    return selected


def main() -> int:
    src_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_ISN_DT00_E
    if not src_dir.is_dir():
        print(f"ERROR: Source dt00_e.img folder not found: {src_dir}")
        return 1

    indexed = build_index(src_dir)
    print(f"Indexed {len(indexed)} unique CRI ADX clips from {src_dir}")

    # Curated PES 2013 dt00_e.img English phrase ranges from ISN PATCH 26
    event_specs = [
        ("kickoff", [(11856, 11883), (11756, 11841)], 2, 2.8, 7.0),
        ("halftime", [(11899, 11913)], 1, 2.5, 6.0),
        ("secondhalf", [(11934, 11958)], 1, 2.5, 6.0),
        ("fulltime", [(15800, 16400), (11934, 11958)], 1, 2.8, 6.5),
        ("goal", [(12006, 12167), (442, 756)], 3, 2.0, 5.0),
        ("own_goal", [(12092, 12167), (700, 760)], 1, 1.8, 4.5),
        ("shot", [(12180, 12351), (2622, 2845)], 2, 1.4, 3.0),
        ("good_shot", [(12368, 12532), (12180, 12351)], 5, 1.4, 3.2),
        ("close_miss", [(12556, 12667)], 3, 1.5, 3.2),
        ("save", [(12686, 13200), (1706, 1885)], 3, 1.4, 3.2),
        ("post", [(13201, 13650), (12556, 12667)], 2, 1.4, 3.2),
        ("attack", [(13651, 14200), (12006, 12167)], 2, 1.6, 3.8),
        ("good_pass", [(14201, 14650), (12180, 12423)], 4, 1.3, 2.8),
        ("cross", [(14651, 14999), (12432, 12532)], 3, 1.3, 2.8),
        ("tackle", [(15000, 15250), (13201, 13650)], 1, 1.4, 3.0),
        ("foul", [(15251, 15450), (13651, 14000)], 1, 1.5, 3.2),
        ("yellow_card", [(15451, 15600), (14001, 14300)], 1, 1.5, 3.5),
        ("red_card", [(15601, 15799), (14301, 14600)], 1, 1.6, 3.8),
        ("corner", [(16401, 16700), (14601, 14900)], 1, 1.4, 3.2),
        ("offside", [(16701, 17312), (14901, 15200)], 1, 1.4, 3.0),
        ("ambient", [(15800, 16400), (11856, 11958)], 6, 2.4, 5.8),
    ]

    used = set()
    manifest = {"source": str(src_dir), "files": {}}

    for prefix, ranges, count, min_d, max_d in event_specs:
        picks = pick_best(indexed, ranges, count, min_d, max_d, used)
        if len(picks) < count:
            raise RuntimeError(f"Insufficient clips found for {prefix}: got {len(picks)}/{count}")
        for idx_num, fid in enumerate(picks, start=1):
            src_path, _, _ = indexed[fid]
            decoded = decode_adx_bytes(src_path.read_bytes())
            if not decoded:
                raise RuntimeError(f"Failed to decode ADX clip {src_path}")
            sr, samples = decoded
            rms = math.sqrt(sum(s * s for s in samples) / max(1, len(samples)))
            if rms < 100.0:
                raise RuntimeError(f"Clip {src_path} is near-silent (rms={rms:.1f})")
            out_name = f"{prefix}_{idx_num:02d}.wav"
            dur = normalize_and_write_wav(samples, sr, OUT_EN_DIR / out_name)
            manifest["files"][out_name] = {
                "source_id": fid,
                "source_file": src_path.name,
                "sample_rate": sr,
                "duration_sec": round(dur, 2),
                "source_rms": round(rms, 1),
            }

    manifest_path = OUT_EN_DIR / "isn_patch_26_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Exported {len(manifest['files'])} ISN PATCH 26 English WAV files to {OUT_EN_DIR}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
