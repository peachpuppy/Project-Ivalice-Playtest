"""Draw the widescreen title background (original art, Project Ivalice).

Developer tool (needs numpy). It writes tools/title_art/title-background-v4.png, which ships with the game. The picture
is drawn here from noise maths only: no game, web or mock-up pixels. Players never run this script; Setup uses the PNG
(tools/make_title_skin.py).
Owner-approved look v4 (2026-11-29): an even mottled-parchment texture in the title's teals, a calmer centre, no lines.

usage: python tools/title_art/draw_title_background.py [OUT.png]
"""
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

W, H = 1920, 1080


def blur(a, r):
    """Separable box blur, 3 passes (about Gaussian), edges clamped; a is 2-D float."""
    for _ in range(3):
        for axis in (0, 1):
            pad = [(0, 0), (0, 0)]
            pad[axis] = (r + 1, r)
            p = np.pad(a, pad, mode='edge')
            c = np.cumsum(p, axis=axis)
            hi = np.take(c, range(2 * r + 1, c.shape[axis]), axis=axis)
            lo = np.take(c, range(0, c.shape[axis] - 2 * r - 1), axis=axis)
            a = (hi - lo) / (2 * r + 1)
    return a


def noise(h, w, cell, seed):
    """Smooth value noise in [-1, 1] with lattice spacing `cell` pixels."""
    g = np.random.default_rng(seed).uniform(-1, 1, (h // cell + 3, w // cell + 3))
    y, x = np.mgrid[0:h, 0:w] / cell
    yi, xi = y.astype(int), x.astype(int)
    fy, fx = y - yi, x - xi
    sy, sx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    a = g[yi, xi] * (1 - sx) + g[yi, xi + 1] * sx
    b = g[yi + 1, xi] * (1 - sx) + g[yi + 1, xi + 1] * sx
    return a * (1 - sy) + b * sy


def fbm(h, w, cell, octaves, seed):
    out = np.zeros((h, w))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += amp * noise(h, w, max(2, cell >> o), seed + o)
        tot += amp
        amp *= 0.5
    return out / tot


def background():
    """Soft mottling at two scales, gently swirled pools (domain-warped noise) and fine paper grain; calmer centre."""
    y, x = np.mgrid[0:H, 0:W].astype(float)
    cx, cy = (x - W / 2) / (W * 0.5), (y - H / 2) / (H * 0.5)
    rad = np.sqrt(cx * cx + cy * cy)
    calm = 0.45 + 0.55 * np.clip((rad - 0.25) / 0.75, 0, 1)
    w1 = fbm(H, W, 320, 4, 11) * 120
    w2 = fbm(H, W, 320, 4, 12) * 120
    big = fbm(H + 512, W + 512, 220, 4, 21)
    iy = np.clip(np.round(y + 256 + w1).astype(int), 0, H + 511)
    ix = np.clip(np.round(x + 256 + w2).astype(int), 0, W + 511)
    pools = blur(big[iy, ix], 3)
    mottle = fbm(H, W, 60, 4, 31) * 0.5 + fbm(H, W, 18, 3, 32) * 0.5
    grain = fbm(H, W, 4, 2, 41) * 0.6 + fbm(H, W, 2, 1, 42) * 0.4
    t = np.clip(0.5 + pools * 0.45 + mottle * 0.40, 0, 1)
    deep = np.array([0, 58, 76], float)
    light = np.array([16, 96, 100], float)
    mid = deep + (light - deep) * 0.35
    img = mid[None, None] + (light - deep)[None, None] * ((t - 0.35)[..., None] * calm[..., None] * 0.9)
    img = img * (1 + grain[..., None] * 0.06)
    vig = np.clip(1 - 0.10 * rad * rad, 0.82, 1)
    return np.clip(img * vig[..., None], 0, 255)


def save_png(path, a):
    """RGB PNG with filter 0 on every row (make_title_skin.py reads exactly this, without numpy)."""
    a = np.ascontiguousarray(np.clip(a, 0, 255).astype(np.uint8))
    h, w = a.shape[:2]
    raw = b''.join(b'\x00' + a[y].tobytes() for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent / 'title-background-v4.png'
    save_png(out, background())
    print('wrote', out)
