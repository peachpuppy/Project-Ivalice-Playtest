# SPDX-License-Identifier: GPL-3.0-or-later
"""Make a private, scale-specific carousel pack from the player's atlas and their PNGs."""
import argparse
import json
from pathlib import Path
import struct

from ffta2_pak import Pak, index_name
from ffta2_text import _open
from make_sprite_pack import read_png, ds_colour


def decode_atlas(member):
    if len(member)<33 or member[32]!=5 or len(member)<33+5*640:
        raise ValueError('expected five 32x40, four-bit menu sprite frames')
    palette=struct.unpack_from('<16H',member)
    frames=[]
    for f in range(5):
        tex=member[33+f*640:33+(f+1)*640]
        screen=[]
        for y in range(40):
            for x in range(32):
                offset=(y//8*4+x//8)*32+y%8*4+x%8//2
                index=(tex[offset]>>((x%2)*4))&15
                screen.append((palette[index]&0x7fff)|0x8000 if index else 0)
        frames.append(screen)
    return frames


def build(rom,atlas,manifest_path,out):
    manifest=json.loads(manifest_path.read_text(encoding='utf-8-sig'))
    scale=manifest['scale']
    if scale not in (2,3,4):
        raise ValueError('expected 2x, 3x or 4x authored images')
    sources={item['index']:item['file'] for item in manifest['sets']['menu']['frames']}
    if set(sources)!=set(range(5)):
        raise ValueError('expected five numbered animation frames')
    src,get=_open(str(rom))
    try:
        name='menu/atl_rom/atl'
        pak=Pak.from_files(get(index_name(name)),get(name+'.pak'))
        frames=decode_atlas(pak.members[atlas].data)
    finally:
        src.close()
    data=bytearray(struct.pack('<4sIII',b'IVMS',1,scale,len(frames)))
    for i,original in enumerate(frames):
        w,h,rows=read_png(manifest_path.parent/sources[i])
        if (w,h)!=(32*scale,40*scale):
            raise ValueError('wrong dimensions for menu frame %d'%i)
        art=[ds_colour(*pixel) for row in rows for pixel in row]
        data.extend(struct.pack('<1280H',*original))
        data.extend(struct.pack('<%dH'%len(art),*art))
    out.write_bytes(data)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--rom',required=True,type=Path)
    parser.add_argument('--atlas',required=True,type=int)
    parser.add_argument('--manifest',required=True,type=Path)
    parser.add_argument('--out',required=True,type=Path)
    args=parser.parse_args()
    if args.atlas<0:
        parser.error('atlas must be nonnegative')
    build(args.rom,args.atlas,args.manifest,args.out)
