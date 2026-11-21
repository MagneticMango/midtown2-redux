"""Find surfaces drawn twice in a dumped frame: triangles from different draws that lie in
the same plane, overlap, and are both depth-tested. Such pairs flicker when the renderer
resolves depth more finely than the game's 16-bit buffer did.
  uv run --no-project --with numpy tools/coplanar.py <frame> [more frames]
"""
import sys, os
from collections import defaultdict
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import framedump as F

def tris(x):
    n = x["nverts"]; idx = x["idx"] if x["idx"] is not None else np.arange(n)
    p = x["prim"]
    if p == 4: return idx[: len(idx) // 3 * 3].reshape(-1, 3)
    if p == 5: return np.stack([idx[:-2], idx[1:-1], idx[2:]], 1)
    if p == 6: return np.stack([np.full(len(idx) - 2, idx[0]), idx[1:-1], idx[2:]], 1)
    return np.zeros((0, 3), int)

for name in sys.argv[1:]:
    fr = F.load(name); T = fr["textures"]
    planes = defaultdict(list)
    for n, x in enumerate(fr["draws"]):
        if not x["nverts"] or not x["rs"]["zenable"]: continue
        w = (np.c_[x["verts"]["pos"], np.ones(x["nverts"])] @ x["world"])[:, :3]
        t = tris(x)
        if not len(t): continue
        a, b, c = w[t[:, 0]], w[t[:, 1]], w[t[:, 2]]
        nrm = np.cross(b - a, c - a); ln = np.linalg.norm(nrm, axis=1)
        ok = ln > 1e-4
        nrm = nrm[ok] / ln[ok, None]; a, b, c = a[ok], b[ok], c[ok]
        # same plane whichever way the triangle is wound
        flip = (nrm[:, 0] < -1e-3) | ((abs(nrm[:, 0]) <= 1e-3) & (nrm[:, 1] < -1e-3)) | ((abs(nrm[:, 0]) <= 1e-3) & (abs(nrm[:, 1]) <= 1e-3) & (nrm[:, 2] < 0))
        nrm[flip] *= -1
        d = (nrm * a).sum(1)
        for i in range(len(a)):
            key = (tuple(np.round(nrm[i] * 200).astype(int)), int(round(d[i] * 20)))
            planes[key].append((n, np.stack([a[i], b[i], c[i]])))
    seen = {}
    for key, lst in planes.items():
        draws = {n for n, _ in lst}
        if len(draws) < 2: continue
        for i, (n1, t1) in enumerate(lst):
            for n2, t2 in lst[i + 1:]:
                if n1 == n2: continue
                lo = np.maximum(t1.min(0), t2.min(0)); hi = np.minimum(t1.max(0), t2.max(0))
                ext = hi - lo
                if (ext < -1e-3).any() or np.sort(ext)[1] < 0.05: continue   # boxes must overlap in two directions
                c1 = t1.mean(0)   # centre of one inside the other's box: a real overlap, not a shared edge
                c2 = t2.mean(0)
                if not ((c1 >= t2.min(0) - 1e-3).all() and (c1 <= t2.max(0) + 1e-3).all()) and not ((c2 >= t1.min(0) - 1e-3).all() and (c2 <= t1.max(0) + 1e-3).all()): continue
                k = (min(n1, n2), max(n1, n2))
                seen.setdefault(k, [0, key, c1])[0] += 1
    print(f"{name}: {len(fr['draws'])} draws, {len(seen)} pairs of draws with overlapping coplanar triangles")
    for (n1, n2), (cnt, key, c) in sorted(seen.items()):
        A, B = fr["draws"][n1], fr["draws"][n2]
        def d(x):
            r = x["rs"]; t = T.get(x["tex"])
            return f"tex {x['tex'] and x['tex'] % 100000}{'' if not t else '(%dx%d)' % (t['w'], t['h'])} blend {r['blend']} zwrite {r['zwrite']} atest {r['atest']} lit {r['lighting']} fvf {x['fvf']:x} ident {bool(np.allclose(x['world'], np.eye(4)))}"
        both_opaque = not A["rs"]["blend"] and not B["rs"]["blend"]
        print(f"  {'OPAQUE x2' if both_opaque else 'blended  '} draws {n1},{n2} x{cnt} at {np.round(c).astype(int).tolist()} normal {(np.array(key[0]) / 200).round(2).tolist()}\n      {d(A)}\n      {d(B)}")
