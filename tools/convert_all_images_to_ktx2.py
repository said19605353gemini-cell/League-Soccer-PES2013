#!/usr/bin/env python3
"""Convert all PNG/JPG/BMP image assets under data/ to Khronos KTX 2.0 (.ktx2)
with full Lanczos mipmap chains and ZLIB supercompression, then update .ase
and SQLite references to point cleanly to .ktx2.
"""

from __future__ import annotations

import os
import re
import sqlite3
import struct
import sys
import zlib
from pathlib import Path
from typing import List, Tuple

from PIL import Image

KTX2_MAGIC = b"\xABKTX 20\xBB\r\n\x1A\n"
VK_FORMAT_R8G8B8_UNORM = 23
VK_FORMAT_R8G8B8A8_UNORM = 37
SUPERCOMPRESSION_NONE = 0
SUPERCOMPRESSION_ZLIB = 3

IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp"}
BITMAP_REF_RE = re.compile(r'(\*BITMAP\s+"[^"]+?)\.(?:png|jpe?g|bmp)(")', re.IGNORECASE)
EXT_SUFFIX_RE = re.compile(r"\.(?:png|jpe?g|bmp)$", re.IGNORECASE)


def build_dfd_basic(channels: int) -> bytes:
    """Build a Khronos Basic Data Format Descriptor for RGB8 or RGBA8."""
    # Channel IDs in KHR_DF_CHANNEL_RGBSDA_* are 0=R, 1=G, 2=B, 15=A (linear bit 0x10 for A).
    channel_ids = [0, 1, 2, 15][:channels]
    sample_blocks = bytearray()
    for idx, ch_id in enumerate(channel_ids):
        bit_offset = idx * 8
        bit_length = 7  # stored as bits - 1
        channel_type = ch_id | (0x10 if ch_id == 15 else 0x00)
        sample_blocks += struct.pack(
            "<HBBIII",
            bit_offset,
            bit_length,
            channel_type,
            0,    # samplePosition[0..3]
            0,    # sampleLower
            255,  # sampleUpper
        )

    descriptor_block_size = 24 + len(sample_blocks)
    total_size = 4 + descriptor_block_size
    bytes_planes = bytes([channels, 0, 0, 0, 0, 0, 0, 0])
    # vendorId=0 (17 bits), descriptorType=0 (15 bits) -> uint32 0
    # versionNumber=2 (16 bits), descriptorBlockSize (16 bits)
    block_header = struct.pack(
        "<IIBBBBBBBB",
        0,
        (2 & 0xFFFF) | ((descriptor_block_size & 0xFFFF) << 16),
        1,  # KHR_DF_MODEL_RGBSDA
        1,  # KHR_DF_PRIMARIES_BT709
        2,  # KHR_DF_TRANSFER_SRGB
        0,  # flags
        0, 0, 0, 0,  # texelBlockDimension 1x1x1x1 stored minus 1
    )
    return struct.pack("<I", total_size) + block_header + bytes_planes + bytes(sample_blocks)


def make_mip_chain(src: Image.Image) -> Tuple[int, List[Tuple[int, int, bytes]]]:
    """Generate full mipmap chain down to 1x1 using high-quality Lanczos filtering.
    Detects whether RGBA alpha is actually used; opaque images are stored as RGB8.
    """
    rgba = src.convert("RGBA")
    alpha_min, _ = rgba.getextrema()[3]
    has_alpha = alpha_min < 255
    channels = 4 if has_alpha else 3

    base = rgba if has_alpha else rgba.convert("RGB")
    w0, h0 = base.size

    levels: List[Tuple[int, int, bytes]] = [(w0, h0, base.tobytes())]
    if has_alpha:
        try:
            premul = base.convert("RGBa")
            use_premul = True
        except Exception:
            premul = base
            use_premul = False
    else:
        premul = base
        use_premul = False

    level_idx = 1
    while True:
        nw = max(1, w0 >> level_idx)
        nh = max(1, h0 >> level_idx)
        prev_w, prev_h, _ = levels[-1]
        if prev_w == 1 and prev_h == 1:
            break
        resized = premul.resize((nw, nh), Image.Resampling.LANCZOS)
        if use_premul:
            resized = resized.convert("RGBA")
        levels.append((nw, nh, resized.tobytes()))
        if nw == 1 and nh == 1:
            break
        level_idx += 1

    return channels, levels


def encode_ktx2(channels: int, levels: List[Tuple[int, int, bytes]]) -> bytes:
    w0, h0, _ = levels[0]
    level_count = len(levels)
    vk_format = VK_FORMAT_R8G8B8A8_UNORM if channels == 4 else VK_FORMAT_R8G8B8_UNORM
    dfd = build_dfd_basic(channels)

    # Compress every level with ZLIB level 9.
    compressed_levels: List[Tuple[bytes, int]] = []
    for _, _, raw in levels:
        comp = zlib.compress(raw, level=9)
        compressed_levels.append((comp, len(raw)))

    header_size = 80
    level_index_size = level_count * 24
    dfd_offset = header_size + level_index_size
    dfd_length = len(dfd)

    # Place mip data smallest-to-largest after DFD, aligned to 4 bytes per KTX2 spec.
    cursor = dfd_offset + dfd_length
    while cursor % 4 != 0:
        cursor += 1
    data_start_pad = cursor - (dfd_offset + dfd_length)

    level_entries: List[Tuple[int, int, int]] = [None] * level_count  # type: ignore
    mip_payload = bytearray()
    for idx in range(level_count - 1, -1, -1):
        comp, raw_len = compressed_levels[idx]
        pad = (-len(mip_payload)) % 4
        if pad:
            mip_payload.extend(b"\x00" * pad)
            cursor += pad
        level_entries[idx] = (cursor, len(comp), raw_len)
        mip_payload.extend(comp)
        cursor += len(comp)

    header = KTX2_MAGIC + struct.pack(
        "<IIIIIIIIIIIIIQQ",
        vk_format,
        1,  # typeSize
        w0,
        h0,
        0,  # pixelDepth
        0,  # layerCount
        1,  # faceCount
        level_count,
        SUPERCOMPRESSION_ZLIB,
        dfd_offset,
        dfd_length,
        0,  # kvdByteOffset
        0,  # kvdByteLength
        0,  # sgdByteOffset
        0,  # sgdByteLength
    )
    assert len(header) == 80

    level_index = bytearray()
    for byte_off, byte_len, uncomp_len in level_entries:
        level_index.extend(struct.pack("<QQQ", byte_off, byte_len, uncomp_len))

    return bytes(header) + bytes(level_index) + dfd + (b"\x00" * data_start_pad) + bytes(mip_payload)


def verify_ktx2_bytes(data: bytes, expected_w: int, expected_h: int, expected_channels: int) -> None:
    if len(data) < 80 + 24 or data[:12] != KTX2_MAGIC:
        raise ValueError("Invalid KTX2 header")
    vk_fmt, _, w, h, _, _, _, lvl_cnt, sc = struct.unpack("<IIIIIIIII", data[12:48])
    if w != expected_w or h != expected_h or lvl_cnt < 1 or sc != SUPERCOMPRESSION_ZLIB:
        raise ValueError("KTX2 metadata mismatch")
    exp_vk = VK_FORMAT_R8G8B8A8_UNORM if expected_channels == 4 else VK_FORMAT_R8G8B8_UNORM
    if vk_fmt != exp_vk:
        raise ValueError("KTX2 vkFormat mismatch")
    off, comp_len, uncomp_len = struct.unpack("<QQQ", data[80:104])
    raw = zlib.decompress(data[off : off + comp_len])
    if len(raw) != uncomp_len or len(raw) != expected_w * expected_h * expected_channels:
        raise ValueError("KTX2 level 0 decompression size mismatch")


def main() -> int:
    repo_root = Path(__file__).resolve().parents[1]
    data_dir = repo_root / "data"
    if not data_dir.is_dir():
        print(f"ERROR: data dir not found: {data_dir}", file=sys.stderr)
        return 1

    sources: List[Path] = []
    stems_seen = {}
    for root, _, files in os.walk(data_dir):
        for fn in sorted(files):
            p = Path(root) / fn
            ext = p.suffix.lower()
            if ext in IMAGE_EXTS:
                stem = str(p.with_suffix("")).lower()
                if stem in stems_seen:
                    print(
                        f"ERROR: Duplicate stem collision: {stems_seen[stem]} vs {p}",
                        file=sys.stderr,
                    )
                    return 1
                stems_seen[stem] = p
                sources.append(p)

    print(f"Found {len(sources)} image files under {data_dir}")
    total_src_bytes = 0
    total_ktx_bytes = 0
    converted_pairs: List[Tuple[Path, Path]] = []

    for src_path in sources:
        src_size = src_path.stat().st_size
        total_src_bytes += src_size
        with Image.open(src_path) as im:
            channels, levels = make_mip_chain(im)
        w0, h0, _ = levels[0]
        ktx_bytes = encode_ktx2(channels, levels)
        verify_ktx2_bytes(ktx_bytes, w0, h0, channels)

        dst_path = src_path.with_suffix(".ktx2")
        tmp_path = src_path.with_suffix(".ktx2.tmp")
        tmp_path.write_bytes(ktx_bytes)
        tmp_path.replace(dst_path)

        total_ktx_bytes += len(ktx_bytes)
        converted_pairs.append((src_path, dst_path))

    # Remove originals only after ALL files succeeded and verified cleanly.
    for src_path, dst_path in converted_pairs:
        if not dst_path.exists() or dst_path.stat().st_size == 0:
            print(f"ERROR: Missing or empty KTX2 output: {dst_path}", file=sys.stderr)
            return 1
        src_path.unlink()

    # Update all .ase bitmap references inside data/.
    ase_updated = 0
    ase_refs = 0
    for root, _, files in os.walk(data_dir):
        for fn in files:
            if Path(fn).suffix.lower() == ".ase":
                p = Path(root) / fn
                txt = p.read_text(encoding="utf-8", errors="ignore")
                new_txt, count = BITMAP_REF_RE.subn(r"\1.ktx2\2", txt)
                if count > 0 and new_txt != txt:
                    p.write_text(new_txt, encoding="utf-8")
                    ase_updated += 1
                    ase_refs += count

    # Update SQLite database logo_url entries.
    db_path = data_dir / "databases" / "default" / "database.sqlite"
    db_rows_updated = 0
    if db_path.exists():
        conn = sqlite3.connect(str(db_path))
        try:
            for tbl in ("leagues", "teams"):
                rows = conn.execute(f"SELECT id, logo_url FROM {tbl}").fetchall()
                for row_id, url in rows:
                    if url:
                        new_url = EXT_SUFFIX_RE.sub(".ktx2", url)
                        if new_url != url:
                            conn.execute(
                                f"UPDATE {tbl} SET logo_url = ? WHERE id = ?",
                                (new_url, row_id),
                            )
                            db_rows_updated += 1
            conn.commit()
        finally:
            conn.close()

    print(
        f"Converted {len(converted_pairs)} images to .ktx2 "
        f"({total_src_bytes / (1024*1024):.2f} MB -> {total_ktx_bytes / (1024*1024):.2f} MB), "
        f"updated {ase_updated} .ase files ({ase_refs} *BITMAP refs) and {db_rows_updated} SQLite rows."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
