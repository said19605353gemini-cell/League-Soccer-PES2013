#!/usr/bin/env python3
"""Generate a razor-sharp 128x128 pure-white diamond/hex goalnetting.ktx2 texture
so in-game shader tinting produces vibrant team-colored goal nets.
"""

from __future__ import annotations

import sys
from pathlib import Path
from PIL import Image, ImageDraw

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
OUT_KTX2 = ROOT / "data" / "media" / "textures" / "stadium" / "goalnetting.ktx2"

sys.path.insert(0, str(TOOLS_DIR))
import convert_all_images_to_ktx2 as ktx2conv  # noqa: E402


def main() -> int:
    size = 128
    img = Image.new("RGBA", (size, size), (255, 255, 255, 0))
    d = ImageDraw.Draw(img)
    # Crisp 16px tiling diamond net mesh in bright neutral white (tinted per club in shader)
    step = 16
    for offset in range(-size, size * 2, step):
        d.line([(offset, 0), (offset + size, size)], fill=(255, 255, 255, 255), width=2)
        d.line([(offset, size), (offset + size, 0)], fill=(255, 255, 255, 255), width=2)
    channels, levels = ktx2conv.make_mip_chain(img)
    data = ktx2conv.encode_ktx2(channels, levels)
    ktx2conv.verify_ktx2_bytes(data, levels[0][0], levels[0][1], channels)
    tmp = OUT_KTX2.with_suffix(".ktx2.tmp")
    tmp.write_bytes(data)
    tmp.replace(OUT_KTX2)
    print(f"Upgraded {OUT_KTX2} ({len(data)} bytes, {len(levels)} mip levels)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
