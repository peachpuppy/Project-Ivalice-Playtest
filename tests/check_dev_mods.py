"""Cross-check the C mod applier against the Python planner on a synthetic image.

usage: check_dev_mods.py DEV_MODS_TEST_EXE OUT_DIR

Builds a tiny hand-made cartridge (tests/nitrofs_fixture.py, no game data),
a mods folder with an in-place NitroFS replacement and a relocated pc.bin
inner file, writes the plan with tools/ivalice_mods.py, the full virtual
cartridge from the Python reference model (expected.bin) and three plans the
runtime must refuse; then runs the C test on that folder.
"""
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
sys.path.insert(0, str(HERE))
import ivalice_mods as im  # noqa: E402
from test_ivalice_mods import make_image  # noqa: E402


def main():
    exe, out = sys.argv[1], Path(sys.argv[2])
    if out.exists():
        shutil.rmtree(out)
    mods = out / "mods"
    (mods / "a" / "pc" / "system" / "rom").mkdir(parents=True)
    (mods / "b" / "nitrofs" / "data").mkdir(parents=True)
    (mods / "a" / "pc" / "system" / "rom" / "table.pak").write_bytes(b"N" * 100)
    (mods / "b" / "nitrofs" / "data" / "small.bin").write_bytes(b"d" * 40)
    image = make_image()
    (out / "image.nds").write_bytes(image)
    plan = im.build_plan(image, mods)
    card = im.VirtualCard(image, plan)
    (out / "expected.bin").write_bytes(card.read(0, card.size))
    good = im.encode_plan(image, plan, im.modset_id(mods))
    (mods / im.PLAN_NAME).write_bytes(good)
    bad1 = bytearray(good)
    bad1[-12] ^= 1                                       # checksum mismatch
    (out / "bad-1.plan").write_bytes(bytes(bad1))
    arm9 = struct.unpack_from("<I", image, 0x20)[0]
    p2 = im.Plan(len(image), len(image))
    p2.add(arm9 + 4, b"\0" * 4, "code")                  # touches the ARM9 binary
    (out / "bad-2.plan").write_bytes(im.encode_plan(image, p2, 0))
    other = bytearray(image)
    other[0x0C] ^= 1                                     # made for another cartridge
    (out / "bad-3.plan").write_bytes(im.encode_plan(bytes(other), im.build_plan(bytes(other), out / "none"), 0))
    r = subprocess.run([exe, str(out)])
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
