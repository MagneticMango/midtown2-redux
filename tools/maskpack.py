"""Pack the glass masks corrected by hand (tools/mapreview.py) into the file the kit
carries: mm2fix-masks.bin, read by the map generator in the DLL (src/mapgen).

    uv run --no-project --with numpy tools/maskpack.py <archive> <mapsdir> <out file>

For every texture with a correction: where its glass is, one value per pixel (run-length
packed), or the statement that it has none. No colour of the game's is in the file: the
maps themselves (relief, height) are made on the player's machine from the player's own
textures. The owner decided on 2026-11-23 that these masks ship with the kit."""
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import detailmaps  # noqa: E402
import tex  # noqa: E402


def rle(values):
    out = bytearray()
    v = values.reshape(-1)
    change = np.flatnonzero(np.diff(v)) + 1
    starts = np.concatenate(([0], change))
    ends = np.concatenate((change, [len(v)]))
    for a, b in zip(starts, ends):
        n = int(b - a)
        while n > 0:
            out += bytes((min(n, 255), int(v[a])))
            n -= 255
    return bytes(out)


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    archive, maps, target = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    files = tex.textures(archive)
    corr = detailmaps.load_corrections(maps)
    body, count, none = bytearray(), 0, 0
    for name in sorted(corr):
        if name not in files or len(name) > 60 or not all(c.isalnum() or c in "_- " for c in name) or name.startswith(" "):
            continue
        day, night, mask = detailmaps.mask_for(files, name, corr, None, maps / "base")
        h, w = mask.shape
        nb = name.encode()
        if float(mask.mean()) < 0.004:
            body += bytes((len(nb),)) + nb + struct.pack("<BHHI", 0, w, h, 0)
            none += 1
        else:
            data = rle(np.clip(mask * 255.0, 0, 255).astype(np.uint8))
            body += bytes((len(nb),)) + nb + struct.pack("<BHHI", 1, w, h, len(data)) + data
        count += 1
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(b"MM2MASK1" + struct.pack("<I", count) + bytes(body))
    print(f"{count} textures ({none} without glass), {target.stat().st_size} bytes: {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
