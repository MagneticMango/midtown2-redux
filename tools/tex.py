"""Read the game's .tex pictures straight from an archive.

    uv run --no-project --with numpy tools/tex.py survey <archive>
    uv run --no-project --with numpy --with pillow tools/tex.py png <archive> <name> <out.png>

Layout, as found by inspection of files of known size (64x64 with 7 levels = 6499 bytes,
64x64 RGB with 2 levels = 15374 bytes): a 14-byte header (width, height, kind, number of
levels, one more 16-bit number, 32 bits of flags), then for the paletted kinds the
colours (4 bytes each: blue, green, red, alpha), then the levels from large to small.
Kinds: see KINDS. Decoded pictures are game data: keep them under work/."""
import struct
import sys
from collections import Counter
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dave import Dave  # noqa: E402

# kind -> (colours in the palette, bytes per pixel, has alpha)
KINDS = {
    1: (256, 1, False),    # 8-bit palette
    14: (256, 1, True),    # 8-bit palette with alpha
    15: (16, 0.5, False),  # 4-bit palette
    16: (16, 0.5, True),   # 4-bit palette with alpha
    17: (0, 3, False),     # blue, green, red
    18: (0, 4, True),      # blue, green, red, alpha
}


def header(data):
    w, h, kind, levels, other, flags = struct.unpack_from("<HHHHHI", data, 0)
    return w, h, kind, levels, other, flags


def expected_size(w, h, kind, levels):
    ncol, bpp, _ = KINDS[kind]
    size = 14 + ncol * 4
    for i in range(levels):
        size += int(max(w >> i, 1) * max(h >> i, 1) * bpp)
    return size


def decode(data):
    """Top level as an array (height, width, 4) of r, g, b, a."""
    w, h, kind, levels, _, _ = header(data)
    if kind not in KINDS:
        raise ValueError(f"kind {kind} not known")
    ncol, bpp, alpha = KINDS[kind]
    at = 14
    if ncol:
        pal = np.frombuffer(data, np.uint8, ncol * 4, at).reshape(ncol, 4)
        at += ncol * 4
        if bpp == 1:
            idx = np.frombuffer(data, np.uint8, w * h, at)
        else:
            raw = np.frombuffer(data, np.uint8, w * h // 2, at)
            idx = np.stack([raw & 15, raw >> 4], axis=1).reshape(-1)
        px = pal[idx].reshape(h, w, 4)
    else:
        n = int(bpp)
        px = np.frombuffer(data, np.uint8, w * h * n, at).reshape(h, w, n)
        if n == 3:
            px = np.concatenate([px, np.full((h, w, 1), 255, np.uint8)], axis=2)
    out = px[:, :, [2, 1, 0, 3]].copy()
    if not alpha:
        out[:, :, 3] = 255
    return out


def textures(archive):
    """name (lower case, no extension) -> the file's bytes, for every .tex in the archive."""
    d = Dave(archive)
    out = {}
    for name in d.entries:
        low = name.lower()
        if low.startswith("texture/") and low.endswith(".tex"):
            out[low[8:-4]] = d.read(name)
    return out


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "survey":
        kinds, sizes, wrong = Counter(), Counter(), 0
        tex = textures(sys.argv[2])
        for name, data in tex.items():
            w, h, kind, levels, other, flags = header(data)
            kinds[(kind, levels, other)] += 1
            sizes[(w, h)] += 1
            if kind not in KINDS or expected_size(w, h, kind, levels) != len(data):
                wrong += 1
                if wrong <= 8:
                    print(f"  size not explained: {name}: {w}x{h} kind {kind} levels {levels} other {other} flags {flags:x}, {len(data)} bytes")
        print(len(tex), "textures;", wrong, "whose size the layout does not explain")
        print("kind, levels, other:", sorted(kinds.items(), key=lambda kv: -kv[1])[:12])
        print("sizes:", sorted(sizes.items(), key=lambda kv: -kv[1])[:10])
        ni = [n for n in tex if n.endswith("_ni") and n[:-3] in tex]
        print(len(ni), "night pictures with a day twin")
        return 0
    if len(sys.argv) >= 5 and sys.argv[1] == "png":
        from PIL import Image
        Image.fromarray(decode(textures(sys.argv[2])[sys.argv[3].lower()]), "RGBA").save(sys.argv[4])
        return 0
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main())
