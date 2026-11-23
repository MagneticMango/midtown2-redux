"""Make surface-detail maps for the game's textures (step 8 of the graphics plan).

    uv run --no-project --with numpy --with pillow tools/detailmaps.py <archive> <outdir> [--sheet N]

For every texture that has a night twin (<name>_ni: the same picture with the walls
darkened and the lit windows painted in) the pair tells which pixels are window glass:
those the night picture leaves brighter than the darkening of the wall explains. From
that mask and the picture a map of the texture's size is made:

    red, green   which way the surface faces (128 = straight out)
    blue         height: 255 = the wall's face, lower = set back (windows)
    alpha        glass: 255 = glass, 0 = not

written as <outdir>/<name>.pam (a format ImageMagick reads; the renderer reads it too).
Corrections made by hand on the review page (tools/mapreview.py, kept in
<outdir>/corrections.json) are applied, also to textures without a night twin. With
--model the classifier in <outdir>/model.npz (tools/maptrain.py, trained on the corrected
masks) makes the masks of the textures not corrected by hand. It decides per colour and
is worse than the rules on shop fronts: an experiment, not the default.
--sheet N also writes <outdir>/sheet.png with N textures: day, night, glass, height.
The maps are derived from game data: they stay under work/ and are not shipped. (What
ships of all this, by the owner's decision: the hand-corrected glass masks alone,
packaging/mm2fix-masks.bin, made by tools/maskpack.py.)"""
import argparse
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tex  # noqa: E402


def lum(rgba):
    c = rgba[:, :, :3].astype(np.float32) / 255.0
    return 0.299 * c[:, :, 0] + 0.587 * c[:, :, 1] + 0.114 * c[:, :, 2]


def blur(a, times=1):
    for _ in range(times):  # 3x3 box, wrapping: the textures repeat
        a = sum(np.roll(np.roll(a, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1)) / 9.0
    return a


def glass_mask(day, night):
    """0..1 per pixel: lit at night beyond what the wall's darkening explains."""
    d, n = lum(day), lum(night)
    ok = d > 0.08
    if ok.sum() < d.size * 0.1:
        return np.zeros_like(d), 1.0
    ratio = np.median(n[ok] / d[ok])          # how much the wall was darkened
    excess = n - d * ratio * 1.25 - 0.04      # light the darkening does not explain
    spread = max(float(np.percentile(n, 99)) - float(np.median(n)), 0.15)
    mask = np.clip(excess / (0.5 * spread), 0.0, 1.0)
    mask = np.clip(blur(mask) * 1.6 - 0.2, 0.0, 1.0)   # close pin holes, drop single pixels
    return mask, float(ratio)


def kmeans(points, k, rounds=8):
    """Centres of k groups of colours (points: n x 3)."""
    if len(points) <= k:
        return points.copy()
    order = np.argsort(points.sum(1), kind="stable")  # (the same order as src/mapgen/mapgen.c)
    centres = points[order[np.linspace(0, len(points) - 1, k).astype(int)]].copy()
    for _ in range(rounds):
        which = np.argmin(((points[:, None, :] - centres[None, :, :]) ** 2).sum(2), 1)
        for i in range(k):
            if (which == i).any():
                centres[i] = points[which == i].mean(0)
    return centres


def spread_by_colour(day, mask):
    """Windows that are not lit at night look by day like those that are: pixels whose day
    colour is nearer to the colours of the glass found than to the colours of the rest
    count as glass too (a little less surely)."""
    c = day[:, :, :3].astype(np.float32) / 255.0
    sure, rest = mask > 0.6, blur(mask, 2) < 0.02
    if sure.sum() < 12 or rest.sum() < 12:
        return mask
    glass, wall = kmeans(c[sure], 3), kmeans(c[rest], 4)
    flat = c.reshape(-1, 3)
    dg = np.sqrt(((flat[:, None, :] - glass[None, :, :]) ** 2).sum(2)).min(1)
    dw = np.sqrt(((flat[:, None, :] - wall[None, :, :]) ** 2).sum(2)).min(1)
    like = ((dg < 0.10) & (dg < 0.6 * dw)).reshape(mask.shape).astype(np.float32)
    like = np.clip(blur(like) * 1.8 - 0.5, 0.0, 1.0)      # areas, not specks
    return np.maximum(mask, 0.8 * like)


def apply_corrections(day, mask, corr):
    """Corrections made by hand on the review page (tools/mapreview.py): colours clicked
    as glass or as not glass count for every pixel of that colour in the picture; boxes
    drawn as glass or not glass count for everything inside them, whatever its colour."""
    if not corr:
        return mask
    if corr.get("none"):
        return np.zeros_like(mask)
    c = day[:, :, :3].astype(np.float32) / 255.0
    mask = mask.copy()
    for key, value in (("glass", 1.0), ("not", 0.0)):
        for rgb in corr.get(key, []):
            near = np.sqrt(((c - np.array(rgb, np.float32) / 255.0) ** 2).sum(2)) < corr.get("reach", 0.09)
            mask[near] = value
    if corr.get("glass") or corr.get("not"):
        mask = np.clip(blur(mask) * 1.5 - 0.25, 0.0, 1.0)
    for x0, y0, x1, y1, value in corr.get("rects", []):   # boxes drawn by hand, in the order drawn
        mask[y0:y1, x0:x1] = value
    return mask


def load_model(outdir):
    """The classifier trained on the corrected masks (tools/maptrain.py), if there is one."""
    p = Path(outdir) / "model.npz"
    if not p.exists():
        return None
    import maptrain
    return maptrain.Net.load(p)


def base_path(basedir, name):
    return Path(basedir) / f"{name}.npy"


def mask_for(files, name, corrections, model=None, basedir=None):
    """The glass mask of a texture. Corrected by hand: the mask the corrections were made
    on (the rules', or the one kept in basedir when they were made on the classifier's)
    with the corrections. Not corrected: the classifier's if there is one and the texture
    has a night twin (it has only learned from such), else the rules'."""
    day = tex.decode(files[name])
    mask = np.zeros(day.shape[:2], np.float32)
    twin = files.get(name + "_ni")
    night = None
    if twin is not None:
        night = tex.decode(twin)
        if night.shape == day.shape:
            mask, _ = glass_mask(day, night)
            mask = spread_by_colour(day, mask)
        else:
            night = None
    if basedir is not None:
        # a mask the shape-aware classifier made for this texture (tools/maptrain2.py --apply)
        # takes the place of the rules'; hand corrections are made on top of it
        learned = Path(basedir).parent / "auto" / f"{name}.npy"
        if learned.exists():
            kept = np.load(learned)
            if kept.shape == mask.shape:
                mask = kept
    corr = corrections.get(name)
    if corr:
        if basedir is not None and base_path(basedir, name).exists():
            kept = np.load(base_path(basedir, name))
            if kept.shape == mask.shape:
                mask = kept
        return day, night, apply_corrections(day, mask, corr)
    if model is not None and night is not None:
        import maptrain
        mask = maptrain.model_mask(model, name, day, night, mask)
    return day, night, mask


def detail_map(day, mask):
    d = lum(day)
    relief = np.clip((d - blur(d, 3)) * 0.6, -0.08, 0.08)       # only the fine detail, weakly
    height = np.clip(1.0 - 0.55 * blur(mask) + relief, 0.0, 1.0)
    gx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5
    gy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5
    k = 3.0                                                       # how steep one step of height is
    nx, ny = -gx * k, -gy * k
    out = np.zeros(day.shape[:2] + (4,), np.uint8)
    out[:, :, 0] = np.clip(nx * 127.0 + 128.0, 0, 255)
    out[:, :, 1] = np.clip(ny * 127.0 + 128.0, 0, 255)
    out[:, :, 2] = np.clip(height * 255.0, 0, 255)
    out[:, :, 3] = np.clip(mask * 255.0, 0, 255)
    return out


def load_corrections(outdir):
    import json
    p = Path(outdir) / "corrections.json"
    return json.loads(p.read_text()) if p.exists() else {}


def write_none(outdir, name):
    """No glass in this texture: no map, and a note <name>.none saying so. Without the note
    the DLL would use the map it makes itself by the rules (src/mapgen), which knows
    nothing of the hand corrections."""
    (Path(outdir) / f"{name}.pam").unlink(missing_ok=True)
    (Path(outdir) / f"{name}.none").write_bytes(b"")


def write_pam(path, rgba):
    h, w = rgba.shape[:2]
    with open(path, "wb") as f:
        f.write(f"P7\nWIDTH {w}\nHEIGHT {h}\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n".encode())
        f.write(rgba.tobytes())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("archive")
    ap.add_argument("outdir")
    ap.add_argument("--sheet", type=int, default=0)
    ap.add_argument("--only", default="", help="only names containing this")
    ap.add_argument("--model", action="store_true", help="use the classifier in <outdir>/model.npz for the textures not corrected by hand")
    args = ap.parse_args()
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    files = tex.textures(args.archive)
    corrections = load_corrections(out)
    model = load_model(out) if args.model else None
    print("classifier:", "used for the textures not corrected by hand" if model is not None else "none (rules only)")
    pairs = sorted(set(n[:-3] for n in files if n.endswith("_ni") and n[:-3] in files and args.only in n) |
                   set(n for n in corrections if n in files and args.only in n))
    made, empty, rows = 0, 0, []
    for name in pairs:
        day, night, mask = mask_for(files, name, corrections, model, out / "base")
        if night is None:
            night = day
        share = float(mask.mean())
        if share < 0.004:
            empty += 1
            write_none(out, name)
            continue
        m = detail_map(day, mask)
        write_pam(out / f"{name}.pam", m)
        (out / f"{name}.none").unlink(missing_ok=True)
        made += 1
        if len(rows) < args.sheet:
            rows.append((name, day, night, m))
    print(f"{len(pairs)} pairs, {made} maps written, {empty} with no glass found")
    if rows:
        from PIL import Image
        cell = 128
        sheet = Image.new("RGB", (cell * 4 + 15, (cell + 5) * len(rows)), (40, 40, 40))
        for i, (name, day, night, m) in enumerate(rows):
            pics = [day[:, :, :3], night[:, :, :3], np.repeat(m[:, :, 3:4], 3, 2), np.repeat(m[:, :, 2:3], 3, 2)]
            for j, p in enumerate(pics):
                sheet.paste(Image.fromarray(np.ascontiguousarray(p[::-1]), "RGB").resize((cell, cell), Image.NEAREST), (j * (cell + 5), i * (cell + 5)))
        sheet.save(out / "sheet.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
