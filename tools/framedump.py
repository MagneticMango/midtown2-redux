"""Reader for mm2fix.frame, the one-frame Direct3D draw stream written by the d3dtrace
module (scripts/ctl.sh <run> dump). Used by the renderer experiments; run it directly for
a summary:  uv run --no-project --with numpy tools/framedump.py work/run/<run>/game/mm2fix.frame

Conventions are Direct3D 7's: row vectors (v' = v * World * View * Proj), left-handed,
y up. Vertex layouts follow the FVF bits."""
import struct
import sys
from collections import Counter

import numpy as np

RS = ["zenable", "zwrite", "blend", "srcblend", "destblend", "atest", "aref", "afunc",
      "lighting", "cull", "fog", "colorkey", "ambient", "colorvertex", "diffusesrc", "fogcolor"]


def vertex_dtype(fvf):
    f = []
    pos = fvf & 0x00E
    if pos == 0x002:
        f.append(("pos", "<f4", 3))
    elif pos == 0x004:
        f += [("pos", "<f4", 3), ("rhw", "<f4")]
    else:
        raise ValueError(f"fvf {fvf:x}")
    if fvf & 0x010: f.append(("normal", "<f4", 3))
    if fvf & 0x020: f.append(("reserved", "<u4"))
    if fvf & 0x040: f.append(("diffuse", "u1", 4))   # b, g, r, a
    if fvf & 0x080: f.append(("specular", "u1", 4))
    for i in range((fvf & 0xF00) >> 8): f.append((f"uv{i}", "<f4", 2))
    return np.dtype(f)


def triangles(prim, nverts, idx):
    """Triangle list (n, 3) of vertex numbers for a draw."""
    i = idx.astype(np.int64) if idx is not None and len(idx) else np.arange(nverts)
    n = len(i)
    if prim == 4:
        return i[: n - n % 3].reshape(-1, 3)
    if n < 3 or prim not in (5, 6):
        return np.zeros((0, 3), np.int64)
    k = np.arange(n - 2)
    if prim == 5:   # strip: every second triangle is wound the other way
        a, b = np.where(k % 2 == 0, i[k], i[k + 1]), np.where(k % 2 == 0, i[k + 1], i[k])
        return np.stack([a, b, i[k + 2]], 1)
    return np.stack([np.full(n - 2, i[0]), i[k + 1], i[k + 2]], 1)   # fan


def load(path):
    data = open(path, "rb").read()
    assert data[:8] == b"MM2FRAME", "not a frame dump"
    version, vw, vh = struct.unpack_from("<3I", data, 8)
    o, textures, draws = 20, {}, []
    while o < len(data):
        tag = data[o:o + 4]; o += 4
        if tag == b"TEX ":
            tid, w, h, bits, rm, gm, bm, am = struct.unpack_from("<8I", data, o); o += 32
            n = w * h * bits // 8
            px = np.frombuffer(data, {16: "<u2", 32: "<u4"}[bits], w * h, o).reshape(h, w); o += n
            rgba = np.ones((h, w, 4), np.float32)
            for c, mask in enumerate((rm, gm, bm, am)):
                if mask:
                    shift = (mask & -mask).bit_length() - 1
                    rgba[..., c] = ((px & mask) >> shift) / (mask >> shift)
            textures[tid] = {"w": w, "h": h, "bits": bits, "alpha": bool(am), "rgba": rgba}
        elif tag == b"DRAW":
            prim, fvf, nv, ni, vsize, tex = struct.unpack_from("<6I", data, o); o += 24
            rs = dict(zip(RS, struct.unpack_from("<16I", data, o))); o += 64
            world, view, proj = (np.frombuffer(data, "<f4", 16, o + 64 * k).reshape(4, 4).astype(np.float64) for k in range(3)); o += 192
            mat = np.frombuffer(data, "<f4", 17, o); o += 68
            lights = []
            for _ in range(8):
                on, ltype = struct.unpack_from("<2I", data, o)
                col, direction = np.frombuffer(data, "<f4", 3, o + 8), np.frombuffer(data, "<f4", 3, o + 20); o += 32
                if on: lights.append({"type": ltype, "diffuse": col, "dir": direction})
            verts = None
            if nv:
                dt = vertex_dtype(fvf); assert dt.itemsize == vsize, (hex(fvf), dt.itemsize, vsize)
                verts = np.frombuffer(data, dt, nv, o); o += nv * vsize
            idx = np.frombuffer(data, "<u2", ni, o) if ni else None; o += ni * 2
            draws.append({"prim": prim, "fvf": fvf, "nverts": nv, "verts": verts, "idx": idx, "tex": tex, "rs": rs,
                          "world": world, "view": view, "proj": proj,
                          "material": {"diffuse": mat[0:4], "ambient": mat[4:8], "specular": mat[8:12], "emissive": mat[12:16], "power": mat[16]},
                          "lights": lights})
        else:
            raise ValueError(f"bad tag {tag!r} at {o - 4}")
    return {"viewport": (vw, vh), "textures": textures, "draws": draws}


if __name__ == "__main__":
    fr = load(sys.argv[1])
    d = fr["draws"]
    tris = [triangles(x["prim"], x["nverts"], x["idx"]) for x in d]
    print(f"viewport {fr['viewport']}, {len(d)} draws, {len(fr['textures'])} textures, "
          f"{sum(x['nverts'] for x in d)} vertices, {sum(len(t) for t in tris)} triangles")
    print("index beyond vertex count in", sum(1 for x in d if x["idx"] is not None and x["nverts"] and x["idx"].max() >= x["nverts"]), "draws")
    c = Counter((x["prim"], hex(x["fvf"]), x["rs"]["zenable"], x["rs"]["lighting"], x["rs"]["blend"], x["rs"]["atest"]) for x in d)
    print("count  (prim, fvf, z, lighting, blend, alphatest)")
    for k, n in c.most_common(): print(f"{n:6d}  {k}")
    print("views:", len({x["view"].tobytes() for x in d}), "projections:", len({x["proj"].tobytes() for x in d}))
    print("identity world:", sum(1 for x in d if np.allclose(x["world"], np.eye(4))))
    v = d[0]["view"]; print("camera position:", (-v[3, :3] @ v[:3, :3].T).round(1))
    pts = np.concatenate([(np.c_[x["verts"]["pos"], np.ones(x["nverts"])] @ x["world"])[:, :3] for x in d if x["nverts"] and x["rs"]["zenable"]])
    print("world bounds of depth-tested draws:", pts.min(0).round(0), pts.max(0).round(0))
    print("lights:", {(tuple(l["dir"].round(2)), tuple(l["diffuse"].round(2))) for x in d for l in x["lights"]})
    print("texture sizes:", Counter((t["w"], t["h"], t["alpha"]) for t in fr["textures"].values()).most_common(6))
