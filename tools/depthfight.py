"""Which draw wins where the game draws two surfaces in one plane: a calculation on a dumped
frame (research 64). Every opaque, depth-tested draw of the frame is put through a software
depth buffer in the game's order, with "less or equal" as the game sets it, three times:
with 32-bit floating-point depth (what our renderer has), with 16-bit depth (what the game
asked for) and with a tie rule ("the later draw wins where two depths are closer than one
16-bit step"). The question: does 16-bit depth by itself give "the later draw wins"?
  uv run --no-project --with numpy tools/depthfight.py <frame> [more frames]
Vertices are transformed in 32-bit floats as a graphics card does; triangles that reach
behind the camera are left out (no clipping here). The frame is game-derived: stays under work/.
"""
import sys, os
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

STEP = 1.0 / 65535.0

for name in sys.argv[1:]:
    fr = F.load(name)
    W, H = fr["viewport"]
    z32 = np.ones((H, W), np.float32); own32 = np.full((H, W), -1, np.int32)
    z16 = np.full((H, W), 65535, np.uint16); own16 = np.full((H, W), -1, np.int32)
    zt = np.ones((H, W), np.float32); ownt = np.full((H, W), -1, np.int32)
    ntri = 0
    for n, x in enumerate(fr["draws"]):
        r = x["rs"]
        if not x["nverts"] or not r["zenable"] or not r["zwrite"] or r["blend"] or x["fvf"] & 0x004: continue   # opaque, depth-tested, not already transformed
        m = (x["world"].astype(np.float32) @ x["view"].astype(np.float32)) @ x["proj"].astype(np.float32)
        clip = np.c_[x["verts"]["pos"].astype(np.float32), np.ones(x["nverts"], np.float32)] @ m
        for t in tris(x):
            c = clip[t]
            if (c[:, 3] <= 1e-3).any(): continue
            ndc = c[:, :3] / c[:, 3:4]
            if (ndc[:, 2] < 0).any() or (ndc[:, 2] > 1).any(): continue
            sx = (ndc[:, 0] * 0.5 + 0.5) * W; sy = (0.5 - ndc[:, 1] * 0.5) * H
            x0, x1 = int(max(np.floor(sx.min()), 0)), int(min(np.ceil(sx.max()), W))
            y0, y1 = int(max(np.floor(sy.min()), 0)), int(min(np.ceil(sy.max()), H))
            if x1 <= x0 or y1 <= y0: continue
            area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0])
            if abs(area) < 1e-6: continue
            px, py = np.meshgrid(np.arange(x0, x1, dtype=np.float32) + 0.5, np.arange(y0, y1, dtype=np.float32) + 0.5)
            b0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area
            b1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area
            b2 = 1.0 - b0 - b1
            inside = (b0 >= 0) & (b1 >= 0) & (b2 >= 0)
            if not inside.any(): continue
            ntri += 1
            z = (b0 * ndc[0, 2] + b1 * ndc[1, 2] + b2 * ndc[2, 2]).astype(np.float32)   # depth is linear over the screen
            v = z32[y0:y1, x0:x1]; o = own32[y0:y1, x0:x1]
            p = inside & (z <= v); v[p] = z[p]; o[p] = n
            q = np.clip(np.rint(z * 65535.0), 0, 65535).astype(np.uint16)
            v = z16[y0:y1, x0:x1]; o = own16[y0:y1, x0:x1]
            p = inside & (q <= v); v[p] = q[p]; o[p] = n
            v = zt[y0:y1, x0:x1]; o = ownt[y0:y1, x0:x1]
            p = inside & (z <= v + STEP); v[p] = np.minimum(z, v)[p]; o[p] = n
    drawn = own32 >= 0
    d_32_16 = drawn & (own32 != own16); d_32_t = drawn & (own32 != ownt); d_16_t = drawn & (own16 != ownt)
    print(f"{name}: {W}x{H}, {ntri} triangles of opaque draws, {int(drawn.sum())} pixels covered")
    print(f"  pixels whose winning draw differs, 32-bit against 16-bit depth: {int(d_32_16.sum())} ({100.0 * d_32_16.sum() / drawn.sum():.2f} %)")
    print(f"    of those, the later draw wins with 16 bits: {int((d_32_16 & (own16 > own32)).sum())}, with 32 bits: {int((d_32_16 & (own32 > own16)).sum())}")
    print(f"  against the rule 'the later draw wins a tie': 32-bit differs in {int(d_32_t.sum())} pixels, 16-bit in {int(d_16_t.sum())}")
    pairs = {}
    for a, b in zip(own32[d_32_16].tolist(), own16[d_32_16].tolist()):
        pairs[(a, b)] = pairs.get((a, b), 0) + 1
    for (a, b), cnt in sorted(pairs.items(), key=lambda kv: -kv[1])[:6]:
        print(f"    draw {a} (32-bit) against draw {b} (16-bit): {cnt} pixels")
