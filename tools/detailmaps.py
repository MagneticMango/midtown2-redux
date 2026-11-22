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
--sheet N also writes <outdir>/sheet.png with N textures: day, night, glass, height.
The maps are derived from game data: they stay under work/ and are not shipped."""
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
    order = np.argsort(points.sum(1))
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
    args = ap.parse_args()
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    files = tex.textures(args.archive)
    pairs = sorted(n[:-3] for n in files if n.endswith("_ni") and n[:-3] in files and args.only in n)
    made, empty, rows = 0, 0, []
    for name in pairs:
        day, night = tex.decode(files[name]), tex.decode(files[name + "_ni"])
        if day.shape != night.shape:
            continue
        mask, ratio = glass_mask(day, night)
        mask = spread_by_colour(day, mask)
        share = float(mask.mean())
        if share < 0.004:
            empty += 1
            continue
        m = detail_map(day, mask)
        write_pam(out / f"{name}.pam", m)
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
                sheet.paste(Image.fromarray(np.ascontiguousarray(p), "RGB").resize((cell, cell), Image.NEAREST), (j * (cell + 5), i * (cell + 5)))
        sheet.save(out / "sheet.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
