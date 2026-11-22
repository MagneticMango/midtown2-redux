"""A second classifier for window glass, deciding per pixel from what is around it
(shape and place, not only colour), trained on the masks corrected by hand with boxes and
colours (tools/mapreview.py). Gradient-boosted trees (scikit-learn: a tool-time library,
nothing of it is shipped).

    uv run --no-project --with numpy --with pillow --with scikit-learn tools/maptrain2.py <archive> <mapsdir> [--sheet N] [--apply]

Measured like tools/maptrain.py: five-fold cross-validation with folds by name family,
next to the rules alone; the textures corrected with boxes (shop fronts and the like)
are also reported on their own. --apply keeps a mask (<mapsdir>/auto/<name>.npy) for every
texture with a night twin that nobody corrected, from a model trained on all labels;
tools/detailmaps.py and the review page then use it in place of the rules' mask, and a
later hand correction is made on top of it. Corrected textures are never touched. Everything written derives from game data and stays under work/."""
import argparse
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import detailmaps  # noqa: E402
import tex  # noqa: E402
from maptrain import box, family  # noqa: E402


def features(name, day, night, rule, use_night=True):
    h, w = day.shape[:2]
    s = max(1, round(max(h, w) / 64))
    c = day[:, :, :3].astype(np.float32) / 255.0
    l = 0.299 * c[:, :, 0] + 0.587 * c[:, :, 1] + 0.114 * c[:, :, 2]
    f = [c[:, :, 0], c[:, :, 1], c[:, :, 2], l, c.max(2) - c.min(2), c[:, :, 2] - c[:, :, 0]]
    for r in (1, 2, 4, 8, 14):
        b = box(l, r * s)
        f += [b, l - b, np.sqrt(np.maximum(box(l * l, r * s) - b * b, 0.0))]
    for r in (3, 8):
        for ch in range(3):
            f.append(box(c[:, :, ch], r * s))
    gx = np.abs(np.roll(l, -s, 1) - np.roll(l, s, 1))
    gy = np.abs(np.roll(l, -s, 0) - np.roll(l, s, 0))
    f += [gx, gy, box(gx, 2 * s), box(gy, 2 * s), box(gx + gy, 6 * s)]
    med = np.median(c.reshape(-1, 3), 0)
    f += [l - float(np.median(l)), np.sqrt(((c - med) ** 2).sum(2)), np.full_like(l, float(l.std())), np.full_like(l, float("win" in name))]
    # rows and columns as a whole: windows come in rows, frames run across the picture
    f += [np.repeat(l.mean(1)[:, None], w, 1), np.repeat(l.mean(0)[None, :], h, 0), np.repeat(l.std(1)[:, None], w, 1), np.repeat(l.std(0)[None, :], h, 0),
          np.repeat((np.arange(h, dtype=np.float32) / h)[:, None], w, 1)]
    n = night[:, :, :3].astype(np.float32) / 255.0
    nl = 0.299 * n[:, :, 0] + 0.587 * n[:, :, 1] + 0.114 * n[:, :, 2]
    ok = l > 0.08
    ratio = float(np.median(nl[ok] / l[ok])) if ok.sum() > l.size * 0.1 else 1.0
    ex = nl - l * ratio
    f += [n[:, :, 0], n[:, :, 1], n[:, :, 2], ex, box(ex, 2 * s), box(ex, 6 * s), n.max(2) - n.min(2), np.full_like(l, float(np.percentile(ex, 95))),
          rule, box(rule, 2 * s), box(rule, 6 * s), np.full_like(l, float(rule.mean()))]
    out = np.stack(f, 2).reshape(h * w, -1).astype(np.float32)
    if not use_night:
        out[:, -12:] = 0.0   # the night twin's part and the rules' mask: a texture without a twin has neither
    return out


def fit(data, names, rng, use_night=True):
    from sklearn.ensemble import HistGradientBoostingClassifier
    xs, ys = [], []
    for n in names:
        day, night, rule, truth = data[n]
        x = features(n, day, night, rule, use_night)
        t = (truth.reshape(-1) > 0.5)
        keep = rng.choice(len(x), min(len(x), 1500), replace=False)
        xs.append(x[keep]); ys.append(t[keep])
    m = HistGradientBoostingClassifier(max_iter=150, learning_rate=0.08, max_leaf_nodes=24, min_samples_leaf=200, l2_regularization=1.0, random_state=0)
    m.fit(np.concatenate(xs), np.concatenate(ys))
    return m


def predict(model, name, day, night, rule, use_night=True):
    m = model.predict_proba(features(name, day, night, rule, use_night))[:, 1].reshape(day.shape[:2]).astype(np.float32)
    return np.clip(detailmaps.blur(m) * 1.5 - 0.25, 0.0, 1.0)


def report(title, masks, data, only=None):
    inter = union = pred = true = 0
    painted, nglass = [], 0
    for n, m in masks.items():
        if only is not None and n not in only:
            continue
        truth = data[n][3]
        p, t = m > 0.5, truth > 0.5
        if truth.mean() < 0.004:
            painted.append(float(m.mean()) >= 0.004)
            continue
        nglass += 1
        inter += (p & t).sum(); union += (p | t).sum(); pred += p.sum(); true += t.sum()
    print(f"{title:34s} glass textures ({nglass}): overlap {inter / max(union, 1) * 100:5.1f} %, of what it marks {inter / max(pred, 1) * 100:5.1f} % is glass, "
          f"of the glass it finds {inter / max(true, 1) * 100:5.1f} %;  'none' ({len(painted)}): {sum(painted)} would still get a map")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("archive")
    ap.add_argument("mapsdir")
    ap.add_argument("--sheet", type=int, default=0)
    ap.add_argument("--apply", action="store_true")
    args = ap.parse_args()
    out = Path(args.mapsdir)
    files = tex.textures(args.archive)
    corr = detailmaps.load_corrections(out)
    rng = np.random.default_rng(0)
    data = {}
    for name in sorted(corr):
        if name in files and name + "_ni" in files:
            day, night, truth = detailmaps.mask_for(files, name, corr, None, out / "base")
            if night is not None:
                data[name] = (day, night, detailmaps.mask_for(files, name, {})[2], truth)
    boxed = {n for n in data if corr[n].get("rects")}
    fams = {}
    for n in data:
        fams.setdefault(family(n), []).append(n)
    folds = [[] for _ in range(5)]
    for f in sorted(fams, key=lambda f: -len(fams[f])):
        min(folds, key=len).extend(fams[f])
    print(f"{len(data)} labelled textures ({len(boxed)} with boxes) in {len(fams)} name families")
    rules = {n: data[n][2] for n in data}
    masks = {}
    for held in folds:
        model = fit(data, [n for n in data if n not in held], rng)
        for n in held:
            masks[n] = predict(model, n, *data[n][:3])
    report("rules alone, all", rules, data)
    report("trees, all (not having seen them)", masks, data)
    day_masks = {}
    for held in folds:
        model = fit(data, [n for n in data if n not in held], rng, False)
        for n in held:
            day_masks[n] = predict(model, n, *data[n][:3], False)
    report("trees, day picture only", day_masks, data)
    report("rules alone, boxed ones", rules, data, boxed)
    report("trees, boxed ones", masks, data, boxed)
    if args.sheet:
        from PIL import Image
        cell = 128
        names = sorted(boxed)[::max(1, len(boxed) // args.sheet)][:args.sheet]
        sheet = Image.new("RGB", ((cell * 4 + 15 + 12) * 2, (cell + 5) * ((len(names) + 1) // 2)), (40, 40, 40))
        for i, n in enumerate(names):
            day, night, rule, truth = data[n]
            pics = [day[:, :, :3]] + [np.repeat((m[:, :, None] * 255).astype(np.uint8), 3, 2) for m in (truth, rule, masks[n])]
            for j, p in enumerate(pics):
                sheet.paste(Image.fromarray(np.ascontiguousarray(p[::-1]), "RGB").resize((cell, cell), Image.NEAREST),
                            ((i % 2) * (cell * 4 + 27) + j * (cell + 5), (i // 2) * (cell + 5)))
        sheet.save(out / "train2-sheet.png")
        print("sheet (day, yours, rules, trees not having seen it):", out / "train2-sheet.png")
    if args.apply:
        model = fit(data, list(data), rng)
        auto = out / "auto"
        auto.mkdir(exist_ok=True)
        made = 0
        for n in sorted(x[:-3] for x in files if x.endswith("_ni") and x[:-3] in files and x[:-3] not in corr):
            day, night, rule = detailmaps.mask_for(files, n, {})
            if night is None:
                continue
            np.save(auto / f"{n}.npy", predict(model, n, day, night, rule))
            made += 1
        print(f"masks kept for {made} textures nobody corrected ({auto}); run tools/detailmaps.py to write the maps")
        # Textures without a night twin: the day-only model's guess at which have windows.
        # Only a list for the review page (and a mask to start from): nothing gets a map
        # until somebody has looked at it.
        import json
        model = fit(data, list(data), rng, False)
        cand = {}
        for n in sorted(files):
            if n.endswith("_ni") or n + "_ni" in files or n in corr:
                continue
            try:
                day = tex.decode(files[n])
            except ValueError:
                continue
            if min(day.shape[:2]) < 32:
                continue
            zero = np.zeros(day.shape[:2], np.float32)
            m = predict(model, n, day, day, zero, False)
            share = float((m > 0.5).mean())
            if share >= 0.03:
                cand[n] = round(share, 3)
                np.save(auto / f"{n}.npy", m)
        (out / "candidates.json").write_text(json.dumps(cand, indent=0, sort_keys=True))
        print(f"textures without a night twin that may have windows: {len(cand)} (candidates.json; the review page lists them)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
