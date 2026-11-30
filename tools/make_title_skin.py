"""Make the widescreen title artwork on the player's own PC (pure Python, no extra packages).

Plain-language summary
----------------------
The 16:9 title shows the game's crest large, on a teal background, with the game's own logo and menu drawn live on
top (runtime/dev_title_crest.hpp). The crest is the game's art, so it is never shipped. Instead this tool:

1. runs the player's own build (made by tools/build_from_rom.py from their verified cartridge dump) without a
   window, on a fresh scratch save, and saves a few frames of the title's intro (frames ~850-920). In those frames
   the game shows the crest alone on both screens, before the logo and menu slide in;
2. keeps the frames with no lettering yet and takes the crest's shape and shading from them;
3. scales and recolours that crest with authored numbers only (position, scale, palette, glow) and lays it on the
   shipped background (tools/title_art/title-background-v4.png, original art);
4. writes the art file the game window reads (IVALICE_DEV_TITLE_SKIN; "IVT3" format).

Nothing taken from the game is stored in the repository or the download: only this code and its numbers.
What the DS screens do not show cannot be rebuilt: the crest's top curl tip, its outer edges and its lowest points
run past the screen edges, so the rebuilt crest fades out softly there (see docs/DEV_LOG_TITLE_SCREEN_20261129.md).

usage: python tools/make_title_skin.py --build BUILD [--out FILE] [--rom ROM] [--keep-run]
       python tools/make_title_skin.py --frames DIR --out FILE      (developer: use frames already captured)
Exit codes: 0 written, 1 bad input, 2 no clean title frame found (no file written; the plain title is used).
"""
import argparse
import hashlib
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = Path(__file__).resolve().parent
RUNNER = HERE / 'run_dev_boot.py'
BACKGROUND = HERE / 'title_art' / 'title-background-v4.png'
ROM_SHA256 = '3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372'

# Intro frames to look at (the runner saves at most 8). The crest shows alone from the end of the fade-in (~875)
# until the logo starts to fade in (~888-895, a little earlier when a save exists).
CAPTURE_FRAMES = (860, 866, 872, 878, 884, 890, 896, 902)
# Same native speed switches as the player launcher (results identical to the reference; only faster).
SPEED = {
    'IVALICE_DEV_NATIVE_SLICE': '128', 'IVALICE_DEV_NATIVE_SLICE_HALT': 'jump',
    'IVALICE_DEV_NATIVE_GEN': '1', 'IVALICE_DEV_NATIVE_CARD': '1', 'IVALICE_DEV_NATIVE_SEARCH': '1',
    'IVALICE_DEV_NATIVE_MATH': '1', 'IVALICE_DEV_NATIVE_MI': '1', 'IVALICE_DEV_ROM_RAM': '1',
    'IVALICE_DEV_BLOCKS': 'lean', 'IVALICE_DEV_NATIVE_GXWAIT': '1', 'IVALICE_DEV_NATIVE_RAMPOLL': '1',
    'IVALICE_DEV_BLOCK_ROW_MAP': '1', 'IVALICE_DEV_BLOCKS_CHAIN': '1', 'IVALICE_DEV_BUS_FAST': '1',
    'IVALICE_DEV_NATIVE_WAIT_JUMP': '1', 'IVALICE_DEV_NATIVE_HALT7_SKIP': '1',
    'IVALICE_DEV_NATIVE_CARD_LONG': '1', 'IVALICE_DEV_3D_WAIT': 'vblank', 'IVALICE_DEV_3D_START': '192',
    'IVALICE_DEV_3D_ROWS': 'worker', 'IVALICE_DEV_3D_BANDS': '2', 'IVALICE_DEV_2D_WORKERS': '2',
}

# ---- authored layout (art pixels, 1920x1080); must match the viewer's v3 reader ----
W, H = 1920, 1080
TEXT_X, TEXT_Y, TEXT_SCALE = 576, 470, 3                 # where the game's own lower screen is drawn
CREST_SCALE = 1.85                                       # art px per DS px for the crest
CREST_X = 960 - 128 * CREST_SCALE                        # DS x 128 (horn, X, book) on the screen centre
CREST_Y = 12 + 114 * CREST_SCALE                         # same placement as the approved v4 art
# The six title check values the viewer uses to recognise the title (colours measured on the game's title menu).
SIGNATURE = (0x7daa7d, 0x61b282, 0x55967d, 0x145565, 0x0c556d, 0x6da686)
# Crest colours: outer teal-green, glow yellow-green, hot centre; glow rises from the book behind the logo.
OUTER, INNER, HOT = (72, 172, 138), (190, 238, 118), (246, 252, 176)
GLOW_DS = (128, 214)                                     # glow centre on the stacked DS screens
HALO_COLOUR = (120, 200, 120)
BACKING_COLOUR = (206, 238, 160)                         # calm pale backing behind the logo lettering


# ---------------------------------------------------------------- files
def read_bmp(path):
    """24/32-bit BMP -> (w, h, rows of (r, g, b) tuples)."""
    b = Path(path).read_bytes()
    off, = struct.unpack_from('<I', b, 10)
    w, h = struct.unpack_from('<ii', b, 18)
    bpp, = struct.unpack_from('<H', b, 28)
    if bpp not in (24, 32):
        raise ValueError('unsupported BMP: ' + str(path))
    step, ah = bpp // 8, abs(h)
    stride = (w * step + 3) & ~3
    rows = []
    for y in range(ah):
        r = off + (ah - 1 - y if h > 0 else y) * stride
        rows.append([(b[r + x * step + 2], b[r + x * step + 1], b[r + x * step]) for x in range(w)])
    return w, ah, rows


def read_background(path):
    """The shipped background: RGB PNG, filter 0 on every row (written by title_art/draw_title_background.py)."""
    b = Path(path).read_bytes()
    if b[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG: ' + str(path))
    p, data, w = 8, b'', 0
    while p < len(b):
        n, t = struct.unpack('>I4s', b[p:p + 8])
        if t == b'IHDR':
            w, h, depth, kind = struct.unpack('>IIBB', b[p + 8:p + 18])
            if (w, h, depth, kind) != (W, H, 8, 2):
                raise ValueError('background must be a 1920x1080 RGB PNG')
        elif t == b'IDAT':
            data += b[p + 8:p + 8 + n]
        p += 12 + n
    raw = zlib.decompress(data)
    s = W * 3 + 1
    if len(raw) != s * H or any(raw[y * s] for y in range(H)):
        raise ValueError('background rows must use PNG filter 0')
    return bytearray(b''.join(raw[y * s + 1:(y + 1) * s] for y in range(H)))


# ---------------------------------------------------------------- capture
def find_exe(build):
    """The newest native build under BUILD/DevBoot/startup-*/native-build-*/ (same rule as the player launcher)."""
    names = ('ivalice_dev_boot.exe', 'ivalice_dev_boot')
    found = [d / n for d in sorted((build / 'DevBoot').glob('startup-*/native-build-*')) for n in names if (d / n).is_file()]
    if not found:
        raise ValueError('no built game under ' + str(build))
    return found[-1]


def capture(build, keep):
    exe = find_exe(build)
    package = exe.parent.parent
    out = package / ('title-art-' + time.strftime('%Y%m%d-%H%M%S'))
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith('IVALICE_DEV_')}
    env.update(SPEED)
    # A one-line input file with no buttons makes the runner stop just after the last captured frame.
    stop = package / ('title-art-stop-' + out.name[len('title-art-'):] + '.txt')
    stop.write_text('%d 0' % (CAPTURE_FRAMES[-1] + 1) + chr(10), encoding='ascii')
    command = [sys.executable, '-B', str(RUNNER), '--exe', str(exe), '--out', str(out), '--seconds', '600',
               '--save-scratch', '--capture-frames', ','.join(map(str, CAPTURE_FRAMES)),
               '--input-replay', str(stop), '--replay-tail-frames', '2',
               '--native-index', 'direct', '--private-root', str(package.parent), '--no-retention']
    print('Running the game once without a window to read its title crest (about a minute)...', flush=True)
    try:
        result = subprocess.run(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    finally:
        stop.unlink()
    frames = out / 'sampled-frames'
    if not frames.is_dir():
        sys.stdout.write(result.stdout.decode('utf-8', 'replace')[-2000:])
        raise ValueError('the game run saved no title frames')
    return out, frames, keep


def load_frames(folder):
    """frame-N/top.bmp + bottom.bmp -> {N: stacked 256x384 rows}."""
    found = {}
    for d in sorted(Path(folder).glob('frame-*')):
        top, bottom = d / 'top.bmp', d / 'bottom.bmp'
        if top.is_file() and bottom.is_file():
            found[int(d.name.split('-')[1])] = read_bmp(top)[2] + read_bmp(bottom)[2]
    return found


def clean_frames(frames):
    """Intro frames that show the crest alone. The picture must be fully faded in (whole-picture green within 3%
    of the brightest frame), and its logo rows (lower screen rows 0-71) must be as bright as the brightest such
    frame: the logo fades in as dark letters, so even a faint logo makes those rows darker."""
    scored = []
    for n, rows in sorted(frames.items()):
        lit = sum(p[1] for row in rows for p in row) / (256 * 384)
        logo = sum(sum(p) for y in range(192, 192 + 72) for p in rows[y]) / (256 * 72 * 3)
        scored.append((n, logo, lit))
    if not scored or max(s[2] for s in scored) < 70:
        return [], scored
    top = max(s[2] for s in scored)
    full = [s for s in scored if s[2] >= top * 0.97]
    brightest = max(s[1] for s in full)
    return [s[0] for s in full if s[1] >= brightest - 0.3], scored


# ---------------------------------------------------------------- crest
def crest_maps(frames, chosen):
    """Per DS pixel (stacked 256x384): crest cover 0..1 and shading 0..1, from the darkest of the chosen frames
    (the intro's moving light then drops out)."""
    alpha, shade = [], []
    for y in range(384):
        arow, srow = [], []
        for x in range(256):
            r = min(frames[n][y][x][0] for n in chosen)
            g = min(frames[n][y][x][1] for n in chosen)
            b = min(frames[n][y][x][2] for n in chosen)
            a = min(1.0, max(0.0, (g - 0x70) / 0x28))           # crest = the light teal shapes
            # What lies past the two screens is unknown, so the crest fades out in a rounded shape before the
            # screen edges instead of ending in straight cuts.
            d = (abs((x - 127.5) / 128.0) ** 3 + abs((y - 191.5) / 192.0) ** 3) ** (1 / 3.0)
            a *= min(1.0, max(0.0, (1.0 - d) / 0.16))
            arow.append(a)
            srow.append(min(1.0, 0.30 + (r + 2 * g + b) / (4 * 255.0)))
        alpha.append(arow)
        shade.append(srow)
    return alpha, shade


def compose(bg, alpha, shade):
    """Background + halo + recoloured crest + calm backing behind the logo -> art bytes (RGB)."""
    art = bg
    gx, gy = CREST_X + GLOW_DS[0] * CREST_SCALE, CREST_Y + GLOW_DS[1] * CREST_SCALE
    # 1) soft light on the paper around the book
    reach = 150 * CREST_SCALE
    for y in range(max(0, int(gy - 2 * reach)), min(H, int(gy + 2 * reach))):
        dy2 = (y - gy) ** 2
        base = y * W * 3
        for x in range(max(0, int(gx - 2.6 * reach)), min(W, int(gx + 2.6 * reach))):
            k = 0.30 * math.exp(-(((x - gx) / 1.3) ** 2 + dy2) / (reach * reach))
            if k < 0.004:
                continue
            i = base + 3 * x
            for c in range(3):
                art[i + c] = int(art[i + c] + (HALO_COLOUR[c] - art[i + c]) * k + 0.5)
    # 2) the crest, recoloured with a glow that rises from the book
    x0, x1 = max(0, int(CREST_X)), min(W, int(CREST_X + 255 * CREST_SCALE))
    y0, y1 = max(0, int(CREST_Y)), min(H, int(CREST_Y + 383 * CREST_SCALE))
    cols = []
    for x in range(x0, x1):
        dx = (x - CREST_X) / CREST_SCALE
        ix = min(254, int(dx))
        cols.append((x, ix, dx - ix, ((x - gx) / 1.5) ** 2))
    for y in range(y0, y1):
        dy = (y - CREST_Y) / CREST_SCALE
        iy = min(382, int(dy))
        fy = dy - iy
        a0, a1, s0, s1 = alpha[iy], alpha[iy + 1], shade[iy], shade[iy + 1]
        gy2 = (y - gy) ** 2
        base = y * W * 3
        for x, ix, fx, gx2 in cols:
            a = (a0[ix] * (1 - fx) + a0[ix + 1] * fx) * (1 - fy) + (a1[ix] * (1 - fx) + a1[ix + 1] * fx) * fy
            if a <= 0.003:
                continue
            s = (s0[ix] * (1 - fx) + s0[ix + 1] * fx) * (1 - fy) + (s1[ix] * (1 - fx) + s1[ix + 1] * fx) * fy
            r = math.sqrt(gx2 + gy2) / CREST_SCALE
            glow = math.exp(-(r / 82) ** 2) ** 0.7
            hot = math.exp(-(r / 38) ** 2) * 0.80
            a *= 0.92
            i = base + 3 * x
            for c in range(3):
                col = OUTER[c] + (INNER[c] - OUTER[c]) * glow
                col = (col + (HOT[c] - col) * hot) * (0.84 + 0.26 * s)
                art[i + c] = max(0, min(255, int(art[i + c] * (1 - a) + col * a + 0.5)))
    # 3) calm, pale backing behind the game's logo + subtitle (DS lower rows 0-60): blurred copy, toward pale glow
    cx, cy = TEXT_X + 127 * TEXT_SCALE, TEXT_Y + 30 * TEXT_SCALE
    rx, ry = 135 * TEXT_SCALE, 40 * TEXT_SCALE
    bx0, bx1 = max(0, int(cx - 1.3 * rx)), min(W, int(cx + 1.3 * rx))
    by0, by1 = max(0, int(cy - 1.3 * ry)), min(H, int(cy + 1.3 * ry))
    blurred = box_blur(art, bx0, by0, bx1, by1, 14)
    bw = bx1 - bx0
    for y in range(by0, by1):
        for x in range(bx0, bx1):
            d = (abs((x - cx) / rx) ** 4 + abs((y - cy) / ry) ** 4) ** 0.25
            m = max(0.0, 1.25 - d)
            if m <= 0:
                continue
            m = (m ** 1.5 / 1.25 ** 1.5) * 0.80
            i = (y * W + x) * 3
            j = ((y - by0) * bw + (x - bx0)) * 3
            for c in range(3):
                calm = blurred[j + c] + (BACKING_COLOUR[c] - blurred[j + c]) * 0.45
                art[i + c] = max(0, min(255, int(art[i + c] + (calm - art[i + c]) * m + 0.5)))
    return art


def box_blur(art, x0, y0, x1, y1, r):
    """Three box passes over a region (edges clamped), floats out, region-sized."""
    w, h = x1 - x0, y1 - y0
    buf = [float(art[(y * W + x) * 3 + c]) for y in range(y0, y1) for x in range(x0, x1) for c in range(3)]
    for _ in range(3):
        for horizontal in (True, False):
            n, m = (w, h) if horizontal else (h, w)
            out = [0.0] * len(buf)
            for line in range(m):
                for c in range(3):
                    at = (lambda k: ((line * w + k) * 3 + c)) if horizontal else (lambda k: ((k * w + line) * 3 + c))
                    vals = [buf[at(k)] for k in range(n)]
                    pre = [0.0]
                    for k in range(-r - 1, n + r):
                        pre.append(pre[-1] + vals[min(n - 1, max(0, k))])
                    for k in range(n):
                        out[at(k)] = (pre[k + 2 * r + 2] - pre[k + 1]) / (2 * r + 1)
            buf = out
    return buf


def write_skin(path, art):
    head = b'IVT3' + struct.pack('<9i', 3, W, H, TEXT_X, TEXT_Y, TEXT_SCALE, round(CREST_X * 256), round(CREST_Y * 256),
                                 round(CREST_SCALE * 256)) + struct.pack('<6I', *SIGNATURE)
    px = bytearray(W * H * 4)
    px[0::4], px[1::4], px[2::4] = art[2::3], art[1::3], art[0::3]
    tmp = Path(path).with_suffix('.tmp')
    tmp.write_bytes(head + bytes(px))
    os.replace(tmp, path)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', type=Path, help='folder written by tools/build_from_rom.py')
    ap.add_argument('--frames', type=Path, help='developer: folder of frame-N/top.bmp+bottom.bmp already captured')
    ap.add_argument('--rom', type=Path, help='optional: check this is the verified cartridge dump')
    ap.add_argument('--out', type=Path, help='art file to write (default: BUILD/title-v4.skin)')
    ap.add_argument('--keep-run', action='store_true', help='keep the capture run folder')
    args = ap.parse_args(argv)
    run = None
    try:
        if args.rom:
            h = hashlib.sha256()
            with open(args.rom, 'rb') as f:
                for block in iter(lambda: f.read(1 << 20), b''):
                    h.update(block)
            if h.hexdigest() != ROM_SHA256:
                raise ValueError('this is not the verified cartridge dump (SHA-256 differs)')
        if bool(args.build) == bool(args.frames):
            raise ValueError('give --build (normal use) or --frames (developer), not both')
        out = args.out or (args.build / 'title-v4.skin' if args.build else None)
        if out is None:
            raise ValueError('--out is needed with --frames')
        bg = read_background(BACKGROUND)
        if args.build:
            run, folder, keep = capture(args.build.resolve(), args.keep_run)
        else:
            folder, keep = args.frames, True
        frames = load_frames(folder)
    except (OSError, ValueError) as error:
        print('Title art not made: ' + str(error), file=sys.stderr)
        return 1
    chosen, scored = clean_frames(frames)
    if not chosen:
        print('Title art not made: no intro frame showed the crest alone (%s). The plain title will be used.'
              % ', '.join('%d logo=%.1f lit=%.0f' % s for s in scored), file=sys.stderr)
        return 2
    print('Crest taken from intro frames ' + ', '.join(map(str, chosen)) + '; composing (about a minute)...', flush=True)
    alpha, shade = crest_maps(frames, chosen)
    art = compose(bg, alpha, shade)
    out.parent.mkdir(parents=True, exist_ok=True)
    write_skin(out, art)
    if run is not None and not keep:
        shutil.rmtree(run, ignore_errors=True)
    print('Wrote ' + str(out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
