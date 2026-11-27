"""Name the textures of a frame dump (tools/framedump.py) by finding each one's picture in
the game's texture archive. The dump holds only the surface's pixels, often reduced to 16
bits; the archive's pictures are compared at the same size and the closest one is taken
when it is close enough.

  uv run --no-project --with numpy tools/frametexnames.py <frame> work/game/mm2tex.ar <out.json>

Writes {texture id (decimal): name or null, ...}. The names are the game's: keep the output
under work/."""
import json
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import framedump  # noqa: E402
import tex  # noqa: E402


def main():
    frame, archive, out = sys.argv[1:4]
    fr = framedump.load(frame)
    by_size = defaultdict(list)
    for name, data in tex.textures(archive).items():
        try:
            px = tex.decode(data)
        except ValueError:
            continue
        by_size[px.shape[:2]].append((name, px[..., :3].astype(np.float32) / 255))
    names, worst = {}, []
    for tid, t in fr["textures"].items():
        cands = by_size.get((t["h"], t["w"]), [])
        best, err = None, 1.0
        rgb = t["rgba"][..., :3]
        for flip in (False, True):   # rows may be stored either way up
            a = rgb[::-1] if flip else rgb
            for name, px in cands:
                e = float(np.abs(a - px).mean())
                if e < err: best, err = name, e
        names[str(tid)] = best if err < 0.04 else None
        worst.append(err)
    found = sum(v is not None for v in names.values())
    print(f"{found} of {len(names)} textures named; error of the worst named "
          f"{max([e for e in worst if e < 0.04], default=0):.3f}")
    Path(out).write_text(json.dumps(names, indent=1))


if __name__ == "__main__":
    main()
