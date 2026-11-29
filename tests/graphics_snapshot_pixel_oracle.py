"""Independent literal RGBA/BMP oracle; no renderer or RGB555 decoder imports."""
import hashlib
import struct

def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value

rgba = bytearray(bytes((130, 130, 130, 255)) * (256 * 192))
for x, y, color in ((0, 0, (251, 0, 0, 255)),
                    (255, 0, (0, 251, 0, 255)),
                    (1, 191, (0, 0, 251, 255)),
                    (255, 191, (251, 251, 251, 255))):
    index = (y * 256 + x) * 4
    rgba[index:index+4] = bytes(color)
header = bytearray(122)
struct.pack_into('<2sIHHI', header, 0, b'BM', 196730, 0, 0, 122)
struct.pack_into('<IiiHHIIiiII', header, 14, 108, 256, 192, 1, 32, 3,
                 196608, 0, 0, 0, 0)
struct.pack_into('<IIIII', header, 54, 0x00ff0000, 0x0000ff00, 0x000000ff,
                 0xff000000, 0x73524742)
bmp = bytearray(header)
for y in reversed(range(192)):
    for x in range(256):
        offset = (y * 256 + x) * 4
        r, g, b, a = rgba[offset:offset+4]
        bmp.extend((b, g, r, a))
for name, data in (('RGBA', rgba), ('BMP', bmp)):
    print('%s bytes=%d FNV=0x%08x SHA256=%s' %
          (name, len(data), fnv(data), hashlib.sha256(data).hexdigest()))
