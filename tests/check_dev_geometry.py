"""Check authored 3D pixels after the existing 2D compositor and BMP writer."""
from collections import Counter
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix='authored-gx-', dir=sys.argv[2]) as temporary:
    output = Path(temporary) / 'frame'
    step = Path(temporary) / 'step'
    wide = Path(temporary) / 'wide'
    wide_step = Path(temporary) / 'wide-step'
    wide_test = os.environ.get('IVALICE_DEV_WIDE') == '1'
    args = [sys.argv[1], str(output), str(step)]
    if wide_test:
        args.extend((str(wide), str(wide_step)))
    result = subprocess.run(args, capture_output=True, text=True, timeout=10,
                            env=dict(os.environ, IVALICE_DEV_SPRITE_DUMP='1', IVALICE_DEV_WIDE_GATE='0'))
    assert result.returncode == 0, (result.stdout, result.stderr)
    assert (output / 'sprites.txt').is_file()
    if wide_test:
        assert (wide / 'wide.bmp').is_file()
        assert {p.name for p in wide_step.iterdir()} == {'top.bmp', 'bottom.bmp'}
        for name in ('top.bmp', 'bottom.bmp'):
            assert (wide_step / name).read_bytes() == (wide / name).read_bytes()
    assert {p.name for p in step.iterdir()} == {'top.bmp', 'bottom.bmp'}
    for name in ('top.bmp', 'bottom.bmp'):
        assert (step / name).read_bytes() == (output / name).read_bytes()
    raw = (output / 'top.bmp').read_bytes()
    offset = struct.unpack_from('<I', raw, 10)[0]
    assert struct.unpack_from('<ii', raw, 18) == (256, 192)
    green, red = (0, 251, 0, 255), (0, 0, 255, 255)
    colors = Counter()
    for y in range(192):
        for x in range(256):
            start = offset + ((191-y)*256+x)*4
            pixel = tuple(raw[start:start+4]);colors[pixel] += 1
            assert pixel in (red, green)
            left, right = 128-(y-48)*2/3, 128+(y-48)*2/3
            if 52 < y < 140 and left+4 < x < right-4:
                assert pixel == red, (x, y, pixel)
            elif y < 44 or y > 148 or x < left-4 or x > right+4:
                assert pixel == green, (x, y, pixel)
    assert 5900 < colors[red] < 6200
    print(result.stdout.strip())
    print('GEOMETRY_FRAME_PASS authored triangle/compositor/interior/background/alpha')

# Run in fresh processes because the device reads the timing options only once.
for wait, start in (('144', '215'), ('vblank', 'check')):
    timing = dict(os.environ, IVALICE_DEV_3D_WAIT=wait, IVALICE_DEV_3D_START=start)
    result = subprocess.run([sys.argv[1], '--raster'], capture_output=True, text=True, timeout=10, env=timing)
    assert result.returncode == 0, (result.stdout, result.stderr)
    if start == 'check':
        expected = 'DEV_3D_START early=3 kept=2 (same_bytes=1) rerendered=1 checked=2 mismatches=0'
        assert expected in result.stderr, result.stderr

# Hide only the first and last display in a three-picture sequence, with and without side margins.
for wide in ('0', '1'):
    settings = dict(os.environ, IVALICE_DEV_WIDE=wide, IVALICE_DEV_HIDE_UI='5-5,7-7', IVALICE_DEV_3D_START='215')
    result = subprocess.run([sys.argv[1], '--hidden-ui'], capture_output=True, text=True, timeout=10, env=settings)
    assert result.returncode == 0, (result.stdout, result.stderr)
