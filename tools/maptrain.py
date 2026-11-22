"""Train a small classifier for window glass on the masks corrected by hand
(tools/mapreview.py), and measure it honestly.

    uv run --no-project --with numpy --with pillow tools/maptrain.py <archive> <mapsdir> [--sheet N]

A texture counts as labelled when it has corrections; its label is its mask after them.
The corrections were made per colour ("this colour is glass in this texture"), so the
classifier decides per colour of a texture too: it sees the colour, how it stands in the
texture (distance from the usual colour, brightness rank, share of the area, how its
pixels lie together), what the night twin does to its pixels and what the rules say.

Measured by five-fold cross-validation, folds by name family so that variants of one
facade never sit on both sides: every labelled texture is predicted by a model that has
not seen it or its relatives. Textures with glass and textures marked "none" are
reported apart, next to the rules alone.

Writes <mapsdir>/model.npz (trained on all labels). The weights derive from game data:
they stay under work/."""
import argparse
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import detailmaps  # noqa: E402
import tex  # noqa: E402


def box(a, r):
    """Mean over a square of 2r+1, wrapping (the textures repeat)."""
    for axis in (0, 1):
        a = sum(np.roll(a, d, axis) for d in range(-r, r + 1)) / (2 * r + 1)
    return a


def colour_features(name, day, night, rule):
    """(colours x NFEAT), the colour index of every pixel, pixels per colour."""
    h, w = day.shape[:2]
    s = max(1, round(max(h, w) / 64))
    c = day[:, :, :3].astype(np.float32) / 255.0
    q = (day[:, :, :3] >> 3).astype(np.int32)
    _, inv = np.unique(q[:, :, 0] * 1024 + q[:, :, 1] * 32 + q[:, :, 2], return_inverse=True)
    inv = inv.reshape(-1)
    n = inv.max() + 1
    count = np.bincount(inv, minlength=n).astype(np.float32)

    def mean(a):
        return np.bincount(inv, a.reshape(-1).astype(np.float64), n).astype(np.float32) / count

    l = 0.299 * c[:, :, 0] + 0.587 * c[:, :, 1] + 0.114 * c[:, :, 2]
    r, g, b, lum = mean(c[:, :, 0]), mean(c[:, :, 1]), mean(c[:, :, 2]), mean(l)
    med = np.median(c.reshape(-1, 3), 0)
    order = np.argsort(lum)
    rank = np.empty(n, np.float32)
    rank[order] = np.cumsum(count[order]) / count.sum()
    ys, xs = np.mgrid[0:h, 0:w]
    # where the colour's pixels are: spread (circular, the textures repeat) and how much they keep together
    spread = []
    for pos, size in ((xs, w), (ys, h)):
        ang = pos / size * 2 * np.pi
        spread.append(1.0 - np.sqrt(mean(np.cos(ang)) ** 2 + mean(np.sin(ang)) ** 2))
    same = sum((np.roll(inv.reshape(h, w), d, ax) == inv.reshape(h, w)) for ax in (0, 1) for d in (-1, 1)) / 4.0
    b1, b3 = box(l, s), box(l, 3 * s)
    f = [r, g, b, lum, np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b), b - r,
         r - med[0], g - med[1], b - med[2], np.sqrt((r - med[0]) ** 2 + (g - med[1]) ** 2 + (b - med[2]) ** 2),
         rank, count / count.sum(), np.log(count / count.sum()) / 6.0, spread[0], spread[1], mean(same),
         mean(l - b3), mean(np.sqrt(np.maximum(box(l * l, s) - b1 * b1, 0.0))), mean(np.sqrt(np.maximum(box(l * l, 3 * s) - b3 * b3, 0.0))),
         mean(b3), np.full(n, float(l.std()), np.float32), np.full(n, float("win" in name), np.float32),
         np.full(n, float(rule.mean()), np.float32), mean(rule), mean(box(rule, 2 * s))]
    if night is not None:
        nc = night[:, :, :3].astype(np.float32) / 255.0
        nl = 0.299 * nc[:, :, 0] + 0.587 * nc[:, :, 1] + 0.114 * nc[:, :, 2]
        ok = l > 0.08
        ratio = float(np.median(nl[ok] / l[ok])) if ok.sum() > l.size * 0.1 else 1.0
        ex = nl - l * ratio
        f += [mean(nl), mean(ex), mean(box(ex, 2 * s)), mean(nc[:, :, 0] - nc[:, :, 2]), np.full(n, float(np.percentile(ex, 95)), np.float32), np.ones(n, np.float32)]
    else:
        f += [np.zeros(n, np.float32)] * 6
    return np.stack(f, 1).astype(np.float32), inv, count


class Net:
    def __init__(self, nin, hidden=16, seed=1):
        rng = np.random.default_rng(seed)
        self.w = [rng.normal(0, np.sqrt(2 / nin), (nin, hidden)).astype(np.float32),
                  rng.normal(0, np.sqrt(1 / hidden), (hidden, 1)).astype(np.float32)]
        self.b = [np.zeros(hidden, np.float32), np.zeros(1, np.float32)]
        self.mean, self.std = np.zeros(nin, np.float32), np.ones(nin, np.float32)

    def forward(self, x):
        a0 = (x - self.mean) / self.std
        a1 = np.maximum(a0 @ self.w[0] + self.b[0], 0)
        z = (a1 @ self.w[1] + self.b[1])[:, 0]
        return a0, a1, 1.0 / (1.0 + np.exp(-np.clip(z, -30, 30)))

    def predict(self, x):
        return self.forward(x)[2]

    def train(self, x, y, wt, epochs=60, batch=512, lr=3e-3, decay=1e-3, seed=2):
        rng = np.random.default_rng(seed)
        self.mean, self.std = x.mean(0), x.std(0) + 1e-3
        params = self.w + self.b
        m = [np.zeros_like(p) for p in params]
        v = [np.zeros_like(p) for p in params]
        step = 0
        for _ in range(epochs):
            order = rng.permutation(len(x))
            for i in range(0, len(x), batch):
                idx = order[i:i + batch]
                a0, a1, p = self.forward(x[idx])
                dz = ((p - y[idx]) * wt[idx] / wt[idx].sum())[:, None]
                g1 = a1.T @ dz + decay * self.w[1]
                d0 = (dz @ self.w[1].T) * (a1 > 0)
                g0 = a0.T @ d0 + decay * self.w[0]
                step += 1
                for k, (prm, g) in enumerate(zip(params, [g0, g1, d0.sum(0), dz.sum(0)])):
                    m[k] = 0.9 * m[k] + 0.1 * g
                    v[k] = 0.999 * v[k] + 0.001 * g * g
                    prm -= lr * (m[k] / (1 - 0.9 ** step)) / (np.sqrt(v[k] / (1 - 0.999 ** step)) + 1e-8)

    def save(self, path):
        np.savez(path, w0=self.w[0], w1=self.w[1], b0=self.b[0], b1=self.b[1], mean=self.mean, std=self.std)

    @staticmethod
    def load(path):
        d = np.load(path)
        n = Net(d["w0"].shape[0], d["w0"].shape[1])
        n.w, n.b, n.mean, n.std = [d["w0"], d["w1"]], [d["b0"], d["b1"]], d["mean"], d["std"]
        return n


def model_mask(net, name, day, night, rule):
    x, inv, _ = colour_features(name, day, night, rule)
    m = net.predict(x)[inv].reshape(day.shape[:2])
    return np.clip(detailmaps.blur(m) * 1.5 - 0.25, 0.0, 1.0)


def family(name):
    return "_".join(re.sub(r"\d+", "", name).split("_")[:3])


def fit(data, names, epochs):
    xs, ys, ws = [], [], []
    for n in names:
        day, night, rule, truth = data[n]
        x, inv, count = colour_features(n, day, night, rule)
        t = np.bincount(inv, truth.reshape(-1).astype(np.float64), len(count)) / count
        xs.append(x); ys.append((t > 0.5).astype(np.float32)); ws.append(np.sqrt(count / count.sum()))
    x, y, w = np.concatenate(xs), np.concatenate(ys), np.concatenate(ws)
    net = Net(x.shape[1])
    net.train(x, y, w, epochs=epochs)
    return net, len(x)


def report(title, masks, data):
    inter = union = pred = true = 0
    painted = []
    nglass = 0
    for n, m in masks.items():
        truth = data[n][3]
        p, t = m > 0.5, truth > 0.5
        if truth.mean() < 0.004:           # marked "none" (or as good as)
            painted.append(float(m.mean()) >= 0.004)
            continue
        nglass += 1
        inter += (p & t).sum(); union += (p | t).sum(); pred += p.sum(); true += t.sum()
    print(f"{title:28s} glass textures ({nglass}): overlap {inter / max(union, 1) * 100:5.1f} %, of what it marks {inter / max(pred, 1) * 100:5.1f} % is glass, "
          f"of the glass it finds {inter / max(true, 1) * 100:5.1f} %;  'none' textures ({len(painted)}): {sum(painted)} would still get a map")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("archive")
    ap.add_argument("mapsdir")
    ap.add_argument("--sheet", type=int, default=0)
    args = ap.parse_args()
    out = Path(args.mapsdir)
    files = tex.textures(args.archive)
    corr = detailmaps.load_corrections(out)
    data = {}
    for name in sorted(corr):
        if name in files:
            day, night, truth = detailmaps.mask_for(files, name, corr, None, out / "base")
            data[name] = (day, night, detailmaps.mask_for(files, name, {})[2], truth)
    fams = {}
    for n in data:
        fams.setdefault(family(n), []).append(n)
    folds = [[] for _ in range(5)]
    for f in sorted(fams, key=lambda f: -len(fams[f])):
        min(folds, key=len).extend(fams[f])
    print(f"{len(data)} labelled textures in {len(fams)} name families; folds of {[len(f) for f in folds]}")
    report("rules alone", {n: data[n][2] for n in data}, data)
    best = None
    for epochs in (15, 40):
        masks = {}
        for held in folds:
            net, _ = fit(data, [n for n in data if n not in held], epochs)
            for n in held:
                masks[n] = model_mask(net, n, *data[n][:3])
        report(f"classifier, {epochs} rounds", masks, data)
        if epochs == 15:
            best = masks
    net, ncol = fit(data, list(data), 15)
    net.save(out / "model.npz")
    print(f"model.npz written from all {len(data)} textures ({ncol} colours)")
    if args.sheet:
        from PIL import Image
        cell = 128
        names = sorted(data)[::max(1, len(data) // args.sheet)][:args.sheet]
        sheet = Image.new("RGB", (cell * 4 + 15, (cell + 5) * len(names)), (40, 40, 40))
        for i, n in enumerate(names):
            day, night, rule, truth = data[n]
            pics = [day[:, :, :3]] + [np.repeat((m[:, :, None] * 255).astype(np.uint8), 3, 2) for m in (truth, rule, best[n])]
            for j, p in enumerate(pics):
                sheet.paste(Image.fromarray(np.ascontiguousarray(p[::-1]), "RGB").resize((cell, cell), Image.NEAREST), (j * (cell + 5), i * (cell + 5)))
        sheet.save(out / "train-sheet.png")
        print("sheet (day, yours, rules, classifier not having seen it):", out / "train-sheet.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
