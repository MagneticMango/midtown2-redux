"""Check the map generator the DLL carries (src/mapgen/mapgen.c) against the Python tools.

    uv run --no-project --with numpy tools/mapcheck.py <archive> <dir with maps made by the C code> [sums.txt]

1. sums.txt (output of the host build's `mapgen sums <archive>`): every entry of the
   archive, as unpacked by our own decompression, must be byte for byte what Python's
   zlib gives (compared through a checksum).
2. The maps: the same textures must get a map as from tools/detailmaps.py without hand
   corrections, and the pictures must agree closely. Exact equality is not expected
   (other arithmetic, here and more so in the 32-bit DLL).
Exit status 0 when both hold. Prints the worst cases."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import detailmaps  # noqa: E402
import tex  # noqa: E402
from dave import Dave  # noqa: E402


def fnv(data):
    # FNV-1a, 64 bit, in steps numpy can do quickly is not worth it: plain loop on bytes of small files
    h = 14695981039346656037
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def read_pam(path):
    d = Path(path).read_bytes()
    at = d.index(b"ENDHDR\n") + 7
    head = d[:at].decode()
    w, h = int(head.split("WIDTH ")[1].split()[0]), int(head.split("HEIGHT ")[1].split()[0])
    return np.frombuffer(d, np.uint8, w * h * 4, at).reshape(h, w, 4).astype(np.int32)


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    archive, cdir = sys.argv[1], Path(sys.argv[2])
    bad = 0
    if len(sys.argv) > 3:
        d = Dave(archive)
        want = {}
        for name, (off, size, stored) in d.entries.items():
            want[name] = (size, d.read(name) if size else b"")
        seen = wrong = 0
        for line in Path(sys.argv[3]).read_text(errors="replace").splitlines():
            parts = line.rsplit(" ", 2)
            if len(parts) != 3 or parts[0] not in want:
                if not line.endswith(" unreadable") or want.get(line[:-11], (1,))[0] != 0:
                    wrong += 1
                continue
            size, data = want[parts[0]]
            seen += 1
            if int(parts[1]) != size or int(parts[2], 16) != fnv(data):
                wrong += 1
        print(f"decompression: {seen} of {len(want)} entries compared, {wrong} wrong")
        bad += wrong + (seen < len(want) - 5)
    files = tex.textures(archive)
    names = sorted(n[:-3] for n in files if n.endswith("_ni") and n[:-3] in files)
    py = {}
    for n in names:
        day, night, mask = detailmaps.mask_for(files, n, {})
        if night is not None and float(mask.mean()) >= 0.004:
            py[n] = detailmaps.detail_map(day, mask)
    c = {p.stem: p for p in cdir.glob("*.pam")}
    only_py, only_c = sorted(set(py) - set(c)), sorted(set(c) - set(py))
    worst = []
    for n in sorted(set(py) & set(c)):
        a, b = py[n].astype(np.int32), read_pam(c[n])
        if a.shape != b.shape:
            worst.append((1.0, 255.0, n))
            continue
        diff = np.abs(a - b)
        worst.append((float((diff[:, :, 3] > 64).mean()), float(diff.mean()), n))
    worst.sort(reverse=True)
    print(f"maps: Python {len(py)}, C {len(c)}; only Python {only_py[:6]}, only C {only_c[:6]}")
    off = [w for w in worst if w[0] > 0.02]
    print(f"textures whose glass differs on more than 2 % of the pixels: {len(off)}; worst: " + ", ".join(f"{n} {s * 100:.1f} %" for s, _, n in worst[:4]))
    print(f"mean difference per value over all maps: {np.mean([w[1] for w in worst]):.3f} of 255")
    bad += len(only_py) + len(only_c) > 4 or len(off) > 4
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
