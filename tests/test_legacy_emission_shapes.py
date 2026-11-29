"""Diagnose special owned rows using the explicit pinned emitter on invented instructions."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import legacy_overlay_registration as compatibility


@unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'explicit pinned emitter required')
class Shapes(unittest.TestCase):
    def test_nv_owned_row_and_unregistered_empty_undefined_body_are_distinguished(self):
        exe=Path(os.environ['IVALICE_CALLBACK_TEST_TRANSLATOR'])
        self.assertEqual(hashlib.sha256(exe.read_bytes()).hexdigest(),compatibility.proof.links.region.PIN_SHA256)
        base=0x02018000
        raw=struct.pack('<3I',0xf1a00000,0xec000000,0xe12fff1e)
        name='copy_cpu0_8'
        with tempfile.TemporaryDirectory() as temp:
            work=Path(temp)
            (work/(name+'.bin')).write_bytes(raw)
            config=(f'[program]\nid="{name}"\ncpu="arm9"\nload_address={base}\nsize={len(raw)}\n'
                    f'entry_pc={base}\nauthoritative_entry_points=true\n[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
            config+=''.join(f'[[entry_point]]\naddr={pc}\nmode="arm"\nname="authored_{pc:x}"\nsize=4\n'
                            for pc in (base,base+4,base+8))
            (work/(name+'.toml')).write_text(config)
            subprocess.run([str(exe),'--config',str(work/(name+'.toml')),'--bin',str(work/(name+'.bin')),
                            '--out',str(work),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],
                           check=True,timeout=20,capture_output=True,
                           env=dict(os.environ,NDSRECOMP_NO_RELOC_SCAN='1'))
            ctx=compatibility.proof._context(work,name,raw,base)
            owners=compatibility.emitted._owners(work,ctx)
            nodes=compatibility.emitted._nodes(ctx['source'],owners,base,len(raw))
            missing=sorted(owners.keys()-nodes.keys())
            kinds=[compatibility.missing_shape(ctx['source'],owners,key,raw,base)['shape'] for key in missing]
            self.assertEqual(missing,[(base,'arm')])
            self.assertEqual(kinds,['arm_nv_fetch_only'])
            self.assertNotIn((base+4,'arm'),owners)
            self.assertIn(f'mode=arm  end=0x{base+4:08X}',ctx['source'])
            self.assertIn((base+8,'arm'),nodes)


if __name__ == '__main__':
    unittest.main()
