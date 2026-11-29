"""Authored table recognition, source continuity and observation binding checks."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import arm7_copy_command_table as table


BASE = 0x02001000
BRANCH = BASE+0x100
SLOT = BASE+0x160
TABLE = BASE+0x180
TARGET = BASE+0x250
TARGETS = [BASE+0x220,TARGET,BASE+0x220]


def store(raw,pc,value):
    struct.pack_into('<I',raw,pc-BASE,value)


def fixture():
    raw=bytearray(0x400)
    ops={-0x64:0xe59f5000 | (SLOT-(BRANCH-0x64+8)),
         -0x30:0xe1d0a0b0,-0x2c:0xe31a0902,-0x28:0x13ca0902,-0x24:0x11a00800,-0x20:0x11a0a820,
         -0x1c:0xe35a0003,-0x18:0x2a000006,-0x14:0xe5896004,-0x10:0xe1c9a0b2,
         -0xc:0xe59d0000,-8:0xe795110a,-4:0xe1a0e00f,0:0xe12fff11}
    for offset,op in ops.items():store(raw,BRANCH+offset,op)
    store(raw,SLOT,TABLE)
    for index,pc in enumerate(TARGETS):store(raw,TABLE+4*index,pc)
    return raw


class Arm7CopyCommandTable(unittest.TestCase):
    def test_indices_and_signed_literal(self):
        raw=fixture()
        def read(pc,n):return raw[pc-BASE:pc-BASE+n]
        result=table.decode_table(read,BRANCH,TARGET)
        self.assertEqual(result['indexed_targets'],TARGETS)
        self.assertEqual(result['observed_index'],1)
        negative=BASE+0x10
        store(raw,BRANCH-0x64,0xe51f5000 | (BRANCH-0x64+8-negative))
        store(raw,negative,TABLE)
        self.assertEqual(table.decode_table(read,BRANCH,TARGET)['literal_slot'],negative)

    def test_reject_mutated_guard_operands_call_and_targets(self):
        for offset,change in ((-0x64,0xe59f4004),(-0x1c,0xe35a0000),(-0x1c,0xe35a0041),(-0x1c,0xe3590003),
                (-0x18,0x3a000006),(-0x18,0x2a000005),(-8,0xe795100a),(-4,0xe1a0d00f),(0,0xe12fff12),
                (SLOT-BRANCH,TABLE+2),(TABLE-BRANCH,TARGET),(TABLE+4-BRANCH,TARGET|1)):
            with self.subTest(offset=offset,change=change):
                raw=fixture();store(raw,BRANCH+offset,change)
                with self.assertRaises(ValueError):
                    table.decode_table(lambda pc,n:raw[pc-BASE:pc-BASE+n],BRANCH,TARGET)

    def test_copied_range_needs_every_original_byte_and_single_linear_origin(self):
        value=b'12345678'
        mapping={BASE+i:{'source':0x900+i} for i in range(len(value))}
        self.assertEqual(table.range_origins(mapping,value,0x900,BASE+0x400000,8,True),(0x900,value))
        with self.assertRaises(ValueError):table.range_origins(mapping,value,0x900,BASE+0x400000,8,False)
        for invalid in ('missing','wrong'):
            altered=dict(mapping)
            if invalid=='missing':del altered[BASE+3]
            else:altered[BASE+3]={'source':0x904}
            with self.assertRaises(ValueError):table.range_origins(altered,value,0x900,BASE,8,True)

    def test_binding_requires_the_matching_stop_owner_and_live_copy(self):
        raw=fixture()
        with tempfile.TemporaryDirectory() as tmp:
            pkg=Path(tmp);run=pkg/'run-01';run.mkdir()
            (run/'process.json').write_text(json.dumps(dict(status='RETURNED',exit=86)))
            (run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=1 pc=%08x mode=ARM instructions=95\n'
                                         '  recent cpu=1 pc=%08x mode=ARM\n' % (TARGET,BRANCH))
            copy=dict(cpu=1,thumb=0,runtime_start=TARGET,pc=TARGET,size=8,source_start=TARGET-BASE+0x900)
            (run/'native-copy.json').write_text(json.dumps(copy))
            files={'.bin':raw,'.c':b'authored dispatcher fixture','_dispatch.c':b'authored dispatch rows'}
            for suffix,data in files.items():(pkg/('owner'+suffix)).write_bytes(data)
            copies=[({'id':'owner'},raw,{(pc,'arm') for pc in range(BRANCH-0x78,BRANCH+0x20,4)})]
            mapping={BASE+i:{'source':0x900+i} for i in range(len(raw))}
            with patch.dict(table.REVIEWED,{k:table.digest(v) for k,v in files.items()},clear=True):
                bind=lambda:table.bind(pkg,run,mapping,raw,0x900,True,copies)
                self.assertEqual(bind()['observed_index'],1)
                (pkg/'owner.c').write_bytes(b'changed')
                with self.assertRaises(ValueError):bind()
                (pkg/'owner.c').write_bytes(files['.c'])
                (run/'native-copy.json').write_text(json.dumps(dict(copy,source_start=copy['source_start']+4)))
                with self.assertRaises(ValueError):bind()
                (run/'native-copy.json').write_text(json.dumps(copy))
                (run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=1 pc=%08x mode=ARM instructions=95\n'
                                             '  recent cpu=1 pc=%08x mode=Thumb\n' % (TARGET,BRANCH))
                with self.assertRaises(ValueError):bind()


if __name__=='__main__':
    unittest.main()
