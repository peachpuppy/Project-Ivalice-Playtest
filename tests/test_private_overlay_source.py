"""Authored metadata and file bytes only; never opens the owned ROM."""
import copy
import io
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from private_overlay_source import read_overlay, sha256, fnv32
from private_dev_copies import copied_target_allowed


def fixture():
    rom = bytearray(4096)
    struct.pack_into('<4I', rom, 0x20, 0x200, 0x02000000, 0x02000000, 64)
    struct.pack_into('<4I', rom, 0x30, 0x240, 0x03800000, 0x03800000, 64)
    struct.pack_into('<4I', rom, 0x48, 0x300, 8, 0x320, 32)
    struct.pack_into('<2I', rom, 0x300, 0x400, 0x480)
    struct.pack_into('<8I', rom, 0x320, 7, 0x01000400, 128, 0, 0, 0, 0, 0)
    rom[0x400:0x480] = bytes((i * 17 + 5) & 255 for i in range(128))
    evidence = dict(cpu=0, ROM_size=len(rom), runtime_start=0x01000400, source_rom_offset=0x400,
                    size=128, overlay_id=7, file_id=0, overlay_table_index=0,
                    observed_transform='identity_copy', matched_window_rom_start=0x410,
                    matched_window_runtime_start=0x01000410, matched_window_size=32,
                    matched_card_words=8, matched_itcm_writes=8, matched_window_unique=True)
    return rom, refresh(rom, evidence)


def refresh(rom, evidence):
    evidence = copy.deepcopy(evidence)
    evidence.update(ROM_sha256=sha256(rom), header_sha256=sha256(rom[:0x170]),
                    overlay_sha256=sha256(rom[0x400:0x480]),
                    overlay_table_sha256=sha256(rom[0x320:0x340]),
                    fat_table_sha256=sha256(rom[0x300:0x308]),
                    matched_window_sha256=sha256(rom[0x410:0x430]))
    return evidence


class OverlaySourceTests(unittest.TestCase):
    def test_large_main_ram_overlay_keeps_itcm_and_ram_bounds(self):
        for size, base, bss, accepted in [
                (65536, 0x02300000, 32, True),
                (68832, 0x02300000, 384, True),
                (73728, 0x02300000, 0, True),
                (73732, 0x02300000, 0, False),
                (32768, 0x01000000, 0, True),
                (32772, 0x01000000, 0, False),
                (32768, 0x01000000, 4, False),
                (65536, 0x023f0000, 4, False)]:
            with self.subTest(size=size, base=base, bss=bss):
                rom, evidence = fixture()
                rom.extend(bytes(max(0, 0x400+size-len(rom))))
                raw = bytes((i*19+3)&255 for i in range(size))
                rom[0x400:0x400+size] = raw
                struct.pack_into('<2I', rom, 0x300, 0x400, 0x400+size)
                struct.pack_into('<3I', rom, 0x324, base, size, bss)
                evidence.update(runtime_start=base, size=size, ROM_size=len(rom),
                                matched_window_runtime_start=base+16)
                evidence = refresh(rom, evidence)
                evidence['overlay_sha256'] = sha256(raw)
                stream = io.BytesIO(rom)
                if accepted:
                    result, actual = read_overlay(stream, evidence, bytes(rom[:0x170]), sha256(rom))
                    self.assertEqual(actual, raw)
                    self.assertEqual(result['bss_bytes'], bss)
                    self.assertTrue(copied_target_allowed(0, base, base+16, size, overlay=True))
                else:
                    with self.assertRaises(ValueError):
                        read_overlay(stream, evidence, bytes(rom[:0x170]), sha256(rom))
                self.assertEqual(stream.getvalue(), rom)
        self.assertFalse(copied_target_allowed(0, 0x01000000, 0x01000010, 65536, overlay=True))
        self.assertFalse(copied_target_allowed(0, 0x02300000, 0x02300010, 73732, overlay=True))
        self.assertFalse(copied_target_allowed(0, 0x02300000, 0x02300010, 32768))

    def test_direct_overlay(self):
        rom, evidence = fixture()
        stream = io.BytesIO(rom)
        result, raw = read_overlay(stream, evidence, bytes(rom[:0x170]), sha256(rom))
        self.assertEqual(raw, bytes(rom[0x400:0x480]))
        self.assertEqual(result['size'], 128)
        self.assertEqual(stream.getvalue(), rom)  # read-only operation, no preload

    def test_identity_and_observation(self):
        rom, evidence = fixture()
        for key, value in [('ROM_sha256', '0' * 64), ('ROM_size', 0), ('header_sha256', '0' * 64),
                           ('overlay_sha256', '0' * 64), ('file_id', 1), ('source_rom_offset', 0x404),
                           ('runtime_start', 0x01000404), ('size', 127), ('overlay_table_index', 1),
                           ('matched_window_runtime_start', 0x01000414), ('matched_window_size', 4097),
                           ('matched_window_rom_start', 0x3fc), ('matched_itcm_writes', 7),
                           ('observed_transform', 'unknown'), ('matched_window_unique', False)]:
            changed = dict(evidence, **{key: value})
            with self.subTest(field=key), self.assertRaises(ValueError):
                read_overlay(io.BytesIO(rom), changed, bytes(rom[:0x170]), sha256(rom))

    def test_reject_unsupported_or_malformed_metadata(self):
        for offset, value in [(0x33c, 0x01000080), (0x32c, 0xfffffff0), (0x328, 127),
                              (0x324, 0x01007fc0), (0x324, 0x02400000), (0x338, 1),
                              (0x300, 0xfffffffc), (0x304, 0x1001), (0x4c, 7),
                              (0x54, 31), (0x50, 0xfffffff0), (0x20, 0x400)]:
            rom, evidence = fixture()
            struct.pack_into('<I', rom, offset, value)
            evidence = refresh(rom, evidence)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                read_overlay(io.BytesIO(rom), evidence, bytes(rom[:0x170]), sha256(rom))

    def test_short_header_and_mutated_rom(self):
        rom, evidence = fixture()
        with self.assertRaises(ValueError):
            read_overlay(io.BytesIO(rom), evidence, bytes(rom[:0x160]), sha256(rom))
        rom[0x450] ^= 1
        with self.assertRaises(ValueError):
            read_overlay(io.BytesIO(rom), evidence, bytes(rom[:0x170]), evidence['ROM_sha256'])

    def test_main_ram_prefix_and_bss_remain_source_only(self):
        rom, evidence = fixture()
        struct.pack_into('<I', rom, 0x324, 0x02300000)
        struct.pack_into('<I', rom, 0x32c, 32)
        evidence.update(runtime_start=0x02300000, matched_window_runtime_start=0x02300010,
                        observation_kind='live_frontier_prefix')
        evidence = refresh(rom, evidence)
        window = bytes(rom[0x410:0x430])
        evidence['matched_prefix_hashes'] = [fnv32(window[:4]), fnv32(window[:8]), fnv32(window)]
        result, raw = read_overlay(io.BytesIO(rom), evidence, bytes(rom[:0x170]), sha256(rom))
        self.assertEqual((len(raw), result['bss_bytes']), (128, 32))
        changed = copy.deepcopy(evidence);changed['matched_prefix_hashes'][2] ^= 1
        with self.assertRaises(ValueError):
            read_overlay(io.BytesIO(rom), changed, bytes(rom[:0x170]), sha256(rom))


if __name__ == '__main__':
    unittest.main()
