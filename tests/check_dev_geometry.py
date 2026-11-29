"""Check authored 3D pixels after the existing 2D compositor and BMP writer."""
from collections import Counter
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix='authored-gx-', dir=sys.argv[2]) as temporary:
    output = Path(temporary) / 'frame'
    result = subprocess.run([sys.argv[1], str(output)], capture_output=True, text=True, timeout=10)
    assert result.returncode == 0, (result.stdout, result.stderr)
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
