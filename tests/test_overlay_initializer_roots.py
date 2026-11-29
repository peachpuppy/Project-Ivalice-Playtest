"""Static metadata and authored bytes only; no private input, compiler or game."""
import io
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from private_overlay_source import read_overlay_initializer_roots, read_overlay, sha256
from test_private_overlay_source import fixture as observed_fixture

BASE = 0x02300000
START = 0x800
SIZE = 128


def fixture(entries=1):
    rom = bytearray(4096)
    struct.pack_into('<4I', rom, 0x20, 0x200, 0x02000000, 0x02000000, 64)
    struct.pack_into('<4I', rom, 0x30, 0x240, 0x03800000, 0x03800000, 64)
    struct.pack_into('<4I', rom, 0x48, 0x300, entries*8, 0x400, entries*32)
    for index in range(entries):
        start = START+index*SIZE
        struct.pack_into('<2I', rom, 0x300+index*8, start, start+SIZE)
        struct.pack_into('<8I', rom, 0x400+index*32,
                         7+index, BASE, SIZE, 32, BASE+64, BASE+80, index, 0)
        rom[start:start+SIZE] = bytes([index+19])*SIZE
        struct.pack_into('<4I', rom, start+64, BASE, BASE+9, BASE, 0)
    return rom


def report(rom):
    stream = io.BytesIO(rom)
    result = read_overlay_initializer_roots(stream, bytes(rom[:0x170]), sha256(rom))
    if stream.getvalue() != rom:
        raise AssertionError('reader modified authored input')
    return result


class InitializerRootTests(unittest.TestCase):
    def test_arm_thumb_and_same_overlay_duplicate_slots(self):
        rom = fixture()
        result = report(rom)
        self.assertEqual(result['schema'], 'ivalice-overlay-initializer-candidates-v1')
        self.assertEqual([(r['address'], r['mode']) for r in result['roots']], [(BASE,'ARM'), (BASE+8,'Thumb')])
        self.assertEqual(result['roots'][0]['initializer_slots'], [BASE+64,BASE+72])
        self.assertEqual(result['roots'][1]['initializer_slots'], [BASE+68])
        self.assertEqual(result['roots'][0]['overlay_sha256'], sha256(rom[START:START+SIZE]))
        self.assertEqual(result['overlays'][0]['status'], 'candidate_roots')
        self.assertEqual(len(result['overlays'][0]['rejected_slots']), 1)

    def test_duplicate_addresses_preserve_overlay_identity(self):
        rom = fixture(2)
        result = report(rom)
        self.assertEqual(len(result['roots']), 4)
        self.assertEqual({(r['overlay_id'],r['overlay_table_index'],r['file_id']) for r in result['roots']}, {(7,0,0),(8,1,1)})
        self.assertEqual(len({r['overlay_sha256'] for r in result['roots']}), 2)
        # Even repeated overlay IDs do not collapse distinct metadata entries.
        struct.pack_into('<I',rom,0x420,7)
        result = report(rom)
        self.assertEqual(len(result['roots']), 4)
        self.assertEqual({r['overlay_table_index'] for r in result['roots']}, {0,1})

    def test_same_canonical_address_different_modes_stay_distinct(self):
        rom=fixture()
        struct.pack_into('<4I',rom,START+64,BASE,BASE|1,BASE,BASE|1)
        roots=report(rom)['roots']
        self.assertEqual([(r['address'],r['mode']) for r in roots],[(BASE,'ARM'),(BASE,'Thumb')])
        self.assertEqual([len(r['initializer_slots']) for r in roots],[2,2])

    def test_nonlocal_misaligned_bss_and_table_targets_reject(self):
        for pointer in (0, 0xffffffff, BASE-4, BASE+SIZE, BASE+SIZE+1,
                        BASE+2, BASE+64, BASE+65, BASE+76, BASE+77):
            rom=fixture()
            struct.pack_into('<4I',rom,START+64,*([pointer]*4))
            with self.subTest(pointer=hex(pointer)):
                result=report(rom)
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['overlays'][0]['status'],'no_local_roots')
                self.assertEqual(len(result['overlays'][0]['rejected_slots']),4)

    def test_target_instruction_fits_end_and_excludes_array(self):
        rom=fixture()
        struct.pack_into('<4I',rom,START+64,BASE+124,BASE+127,BASE+80,BASE+81)
        self.assertEqual([(r['address'],r['mode']) for r in report(rom)['roots']],
                         [(BASE+124,'ARM'),(BASE+126,'Thumb'),(BASE+80,'ARM'),(BASE+80,'Thumb')])
        struct.pack_into('<4I',rom,START+64,BASE+126,BASE+129,BASE+128,BASE+131)
        self.assertEqual(report(rom)['roots'],[])

    def test_empty_arrays_have_no_roots(self):
        for begin,end in ((0,0),(BASE,BASE),(BASE+SIZE,BASE+SIZE)):
            rom=fixture();struct.pack_into('<2I',rom,0x410,begin,end)
            with self.subTest(begin=begin):
                result=report(rom)
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['overlays'][0]['status'],'no_initializer_array')

    def test_initializer_bounds_alignment_and_bss_reject(self):
        for begin,end in ((0,BASE+80),(BASE+64,0),(BASE+65,BASE+80),
                          (BASE+64,BASE+79),(BASE+80,BASE+64),(BASE-4,BASE+80),
                          (BASE+64,BASE+SIZE+4),(BASE+SIZE,BASE+SIZE+4),
                          (0xfffffff0,0xfffffffc),(BASE+SIZE+4,BASE+SIZE+4)):
            rom=fixture();struct.pack_into('<2I',rom,0x410,begin,end)
            with self.subTest(begin=begin,end=end):
                result=report(rom)
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['overlays'][0]['status'],'rejected')

    def test_compressed_or_flagged_overlay_skipped_without_hiding_other_overlay(self):
        for flags in (0x01000080,0x02000000,128,0xffffffff):
            rom=fixture(2);struct.pack_into('<I',rom,0x41c,flags)
            with self.subTest(flags=flags):
                result=report(rom)
                self.assertEqual(result['overlays'][0]['status'],'rejected')
                self.assertEqual({r['overlay_id'] for r in result['roots']},{8})

    def test_bad_payload_binding_bounds_or_initial_image_overlap(self):
        for offset,value in ((0x418,2),(0x300,0xfffffff0),(0x304,START+127),
                             (0x404,BASE+2),(0x404,0x02400000),(0x408,65540),
                             (0x40c,0xffffffff),(0x20,START)):
            rom=fixture();struct.pack_into('<I',rom,offset,value)
            with self.subTest(offset=hex(offset),value=value):
                result=report(rom)
                self.assertEqual(result['roots'],[])
                self.assertEqual(result['overlays'][0]['status'],'rejected')

    def test_payload_overlapping_metadata_rejects(self):
        rom=fixture()
        struct.pack_into('<2I',rom,0x300,0x400,0x480)
        self.assertEqual(report(rom)['overlays'][0]['status'],'rejected')
        self.assertEqual(report(rom)['roots'],[])

    def test_global_rom_header_and_table_binding_rejects(self):
        rom=fixture()
        with self.assertRaises(ValueError):
            read_overlay_initializer_roots(io.BytesIO(rom),bytes(rom[:0x170]),'0'*64)
        header=bytearray(rom[:0x170]);header[0]^=1
        with self.assertRaises(ValueError):
            read_overlay_initializer_roots(io.BytesIO(rom),bytes(header),sha256(rom))
        for offset,value in ((0x12,1),(0x4c,7),(0x54,31),(0x50,0xfffffff0),
                             (0x48,0),(0x48,0x400)):
            damaged=bytearray(rom)
            struct.pack_into('<B' if offset==0x12 else '<I',damaged,offset,value)
            with self.subTest(offset=hex(offset)),self.assertRaises(ValueError): report(damaged)

    def test_itcm_alias_window_bounds_are_preserved(self):
        rom=fixture()
        struct.pack_into('<4I',rom,0x404,0x01007fc0,SIZE,0,0)
        self.assertEqual(report(rom)['overlays'][0]['status'],'rejected')

    def test_positive_itcm_and_source_change_during_scan(self):
        rom=fixture()
        base=0x01000400
        struct.pack_into('<5I',rom,0x404,base,SIZE,0,base+64,base+80)
        struct.pack_into('<4I',rom,START+64,base,base+9,base,0)
        self.assertEqual([(r['address'],r['mode']) for r in report(rom)['roots']],[(base,'ARM'),(base+8,'Thumb')])
        class ChangedSource(io.BytesIO):
            def read(self,size=-1):
                if self.tell()==START and size==SIZE:
                    self.getbuffer()[START+90] ^= 1
                return super().read(size)
        with self.assertRaisesRegex(ValueError,'ROM changed'):
            read_overlay_initializer_roots(ChangedSource(rom),bytes(rom[:0x170]),sha256(rom))

    def test_existing_reader_return_keys_remain_unchanged(self):
        rom,evidence=observed_fixture()
        identity,raw=read_overlay(io.BytesIO(rom),evidence,bytes(rom[:0x170]),sha256(rom))
        self.assertEqual(set(identity), {'cpu','runtime_start','source_rom_offset','size','overlay_id',
                         'file_id','overlay_table_index','overlay_sha256','overlay_table_sha256',
                         'fat_table_sha256','bss_bytes'})
        self.assertEqual(raw,bytes(rom[0x400:0x480]))


if __name__=='__main__': unittest.main()
