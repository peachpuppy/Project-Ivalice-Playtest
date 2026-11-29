"""Authored channel registration, IPC executable guards, and negative control cases."""
import hashlib
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import test_arm9_r2_callbacks as fixture
import prepare_private_inline_switch_batch as batch
import static_fifo_callbacks as fifo


BASE, SETTER = fixture.BASE, fixture.CALLEE
HERE = Path(__file__).parent/'fixtures'/'arm9-fifo-callback-v1'


def payload():
    data = bytearray(128)
    call = 0xeb000000 | (((SETTER-BASE-16)//4) & 0xffffff)
    struct.pack_into('<4I',data,0,0xe59f1038,0xe3a0000a,call,0xe12fff1e)
    struct.pack_into('<I',data,64,BASE+96)
    struct.pack_into('<I',data,96,0xe12fff1e)
    return bytes(data)


class Registration(unittest.TestCase):
    def setUp(self):
        self.raw = payload()
        self.site, = fifo.windows(self.raw,BASE,SETTER)
        self.source,self.dispatch = [(HERE/name).read_text() for name in ('caller.c','caller_dispatch.c')]
        self.known = fifo.inventory._dispatch('copy_cpu0_4',self.dispatch,self.raw,BASE)

    def certify(self,source=None):
        rows = fifo.emitted.certified_rows(source or self.source,self.dispatch,self.raw,BASE,self.known)
        return fifo.certify(self.site,self.raw,BASE,rows,self.known)

    def test_emitted_channel_literal_and_callee(self):
        self.assertEqual((self.site['channel'],self.site['target']), (10,BASE+96))
        self.assertTrue(self.certify())
        for old,new in [('g_cpu.R[1] = _v_', 'g_cpu.R[2] = _v_'),
                        ('g_cpu.R[0] = _r_', 'g_cpu.R[1] = _r_'),
                        ('runtime_link_call(&_lnk_02018008_c)', 'runtime_link_call(&_lnk_02018004_c)')]:
            self.assertIn(old,self.source)
            self.assertFalse(self.certify(self.source.replace(old,new)))
        for pc in (BASE,BASE+4,BASE+8):
            rows = fifo.emitted.certified_rows(self.source,self.dispatch,self.raw,BASE,self.known)
            self.assertFalse(fifo.certify(self.site,self.raw,BASE,rows,self.known-{(pc,'arm')}))
        with self.assertRaisesRegex(ValueError,'bind the resident'):
            batch.plan(None,None,None,case_pattern='r1_fifo_channel',callback_anchor_bank='copy_cpu0_7')

    def test_invalid_targets_channels_and_callees(self):
        self.assertEqual(list(fifo.windows(self.raw,BASE,SETTER+4)),[])
        for off,value in [(0,0xe59f2038),(4,0xe3a00000),(4,0xe3a00020),(4,0xe3a0100a),
                          (8,0xea000000),(64,BASE+97),(64,BASE+64),(64,BASE+8),(64,BASE+128)]:
            altered = bytearray(self.raw)
            struct.pack_into('<I',altered,off,value)
            with self.subTest(off=off,value=value):
                self.assertEqual(list(fifo.windows(altered,BASE,SETTER)),[])

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'pinned translator required')
    def test_pinned_authored_translation(self):
        built = fixture.emit(self.raw,(BASE,))
        for actual,expected in zip(built,(self.source,self.dispatch)):
            self.assertEqual(actual[actual.index('#include'):].rstrip(),expected.rstrip())


class ResidentValidation(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.package = Path(temp.name)
        self.image = bytearray(0xae40)
        struct.pack_into('<I',self.image,0xac70,BASE+0x140)
        address = BASE + 0xac2c
        end = BASE + 0xae3c
        body = f'void authored_cpu0_dev_{address:x}_arm(void) {{ return; }}\n'
        self.code = self.package/'authored_cpu0.c'
        self.code.write_text(body+f'void authored_cpu0_dev_{end:x}_arm(void) {{ return; }}\n')
        self.table = self.package/'authored_cpu0_dispatch.c'
        arrays, descriptors, rows = [], [], []
        for i, pc in enumerate(range(address,end+4,4)):
            guard = f'g_validation_fixture_{i}'
            data = ''.join(f'0x{v:02X}u,' for v in self.image[pc-BASE:pc-BASE+4])
            arrays.append(f'static const uint8_t {guard}_bytes[] = {{{data}}};')
            descriptors.append(f'static const NdsStaticValidation {guard} = {{0x{pc:08X}u, 4u, {guard}_bytes, 0, 0u}};')
            rows.append(f'    {{0x{pc:08X}u, 0u, authored_cpu0_dev_{pc:x}_arm, &{guard}}},')
        # Real code places these two independent definition ranges megabytes apart.
        header = 'const NdsDispatchEntry g_dispatch_authored_cpu0[] = {'
        self.contents = '\n'.join(arrays+['/*'+'x'*150000+'*/']+descriptors+[header]+rows+['};'])+'\n'
        self.table.write_text(self.contents)
        guest_hash = hashlib.sha256(self.image[0xac2c:0xae3c]).hexdigest()
        native_hash = hashlib.sha256(fifo.inventory.links._compact(body).encode()).hexdigest()
        for name, value in [('GUEST_DIGEST',guest_hash),('EMITTED_DIGEST',native_hash)]:
            hold = patch.object(fifo,name,value)
            hold.start()
            self.addCleanup(hold.stop)

    def bind(self):
        return fifo.bind_resident(self.package,self.image,BASE)

    def test_independent_ranges_bind_resident_and_reject_mutations(self):
        self.assertEqual(self.bind()['table_address'],BASE+0x140)
        for old,new in [
                ('fixture_4_bytes[] = {0x00u','fixture_4_bytes[] = {0x99u'),
                ('4u, g_validation_fixture_4_bytes','4u, g_validation_fixture_5_bytes'),
                ('authored_cpu0_dev_2022c3c_arm','authored_cpu0_dev_deadbeef_arm'),
                ('static const NdsStaticValidation g_validation_fixture_10 =',
                 '// static const NdsStaticValidation g_validation_fixture_10 =')]:
            with self.subTest(old=old):
                self.assertIn(old,self.contents)
                self.table.write_text(self.contents.replace(old,new,1))
                with self.assertRaisesRegex(ValueError,'registration, owner or validation'):
                    self.bind()
        self.table.write_text(self.contents.replace('g_dispatch_authored_cpu0','g_dispatch_other'))
        with self.assertRaisesRegex(ValueError,'dispatch table'):
            self.bind()
        self.table.write_text(self.contents)
        self.code.write_text(self.code.read_text().replace('return;', 'for (;;);',1))
        with self.assertRaisesRegex(ValueError,'effects differ'):
            self.bind()
        self.image[0xac2c] ^= 1
        with self.assertRaisesRegex(ValueError,'installation and receive'):
            self.bind()


if __name__ == '__main__':
    unittest.main()
