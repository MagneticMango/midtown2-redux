"""Haze over a still of tools/render_stills.py, from its distance picture: the light of
what lies d metres away is dimmed by exp(-d * density) and the colour of the air takes its
place. Display space, an approximation good enough for a comparison still.

  uv run --no-project --with numpy --with pillow tools/stills_post.py <still.png> <still-distance.png> <out.png> [density per metre, default 0.0006]"""
import sys

import numpy as np
from PIL import Image

src, dist, out = sys.argv[1:4]
k = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0006
img = np.asarray(Image.open(src).convert("RGB")).astype(np.float32) / 255
d = np.asarray(Image.open(dist)).astype(np.float32) / 65535 * 4000
d[d <= 0] = 4000   # nothing hit: the sky, hazy already
d = np.asarray(Image.fromarray(d).resize(img.shape[1::-1]))
t = np.exp(-d * k)[..., None]
air = np.array([0.80, 0.86, 0.94], np.float32)
Image.fromarray((np.clip(img * t + air * (1 - t), 0, 1) * 255 + 0.5).astype(np.uint8)).save(out)
