"""Authored task-argument setup, exact ARM emission, and resident identity controls."""
import hashlib
import os
from pathlib import Path
import struct
import unittest
from unittest.mock import patch

import test_arm9_r2_callbacks as fixture
import static_task_callbacks as tasks


BASE, CALLEE = fixture.BASE, fixture.CALLEE
HERE = Path(__file__).parent/'fixtures'/'arm9-task-entry-v1'


def payload():
    raw = bytearray(128)
    # LDR r1,literal; MOV r0,#6; STR r3,[r4,#4]; MOV r2,#1024; MOV r3,#1; BL; BX LR.
    ops = [0xe59f1038, 0xe3a00006, 0xe5843004, 0xe3a02b01, 0xe3a03001,
           0xeb000000 | ((CALLEE-(BASE+28))//4 & 0xffffff), 0xe12fff1e]
    struct.pack_into('<7I', raw, 0, *ops)
    struct.pack_into('<I', raw, 64, BASE+96)
    struct.pack_into('<I', raw, 96, 0xe12fff1e)
    return bytes(raw)


class TaskCallbackTests(unittest.TestCase):
    def setUp(self):
        self.raw = payload()
        self.source,self.dispatch = [(HERE/name).read_text(encoding='utf-8') for name in ('caller.c','caller_dispatch.c')]
        self.known = tasks.inventory._dispatch('copy_cpu0_4', self.dispatch, self.raw, BASE)
        self.site, = tasks.caller_windows(self.raw,BASE,CALLEE,4,factory=CALLEE)

    def certify(self, source=None, known=None):
        known = self.known if known is None else known
        rows = tasks.emitted.certified_rows(source or self.source,self.dispatch,self.raw,BASE,known)
        return tasks.certify(self.site,self.raw,BASE,rows,known)

    def test_setup_preserves_pointer_across_store(self):
        result = self.certify()
        self.assertEqual((result['target'],result['stack_size'],result['call']), (BASE+96,1024,BASE+20))
        self.assertIsNone(self.certify(known=self.known-{(BASE+8,'arm')}))
        for old,new in [('g_cpu.R[1] = _v_', 'g_cpu.R[0] = _v_'),
                        ('bus_write_u32(', 'bus_write_u16('),
                        ('g_cpu.R[2] = _r_', 'g_cpu.R[1] = _r_')]:
            with self.subTest(old=old):
                self.assertIn(old,self.source)
                self.assertIsNone(self.certify(self.source.replace(old,new)))

    def test_pointer_extent_mode_and_destination(self):
        for value in [BASE+97, BASE+64, BASE+4, BASE+128]:
            raw=bytearray(self.raw)
            struct.pack_into('<I',raw,64,value)
            self.assertEqual(list(tasks.caller_windows(raw,BASE,CALLEE,4)),[])
        self.assertEqual(list(tasks.caller_windows(self.raw,BASE,CALLEE+4,8)),[])
        self.assertEqual(list(tasks.caller_windows(self.raw,BASE,CALLEE,4,target=BASE+100)),[])

    def test_version_and_witnesses_bind_the_factory(self):
        image = bytes(0x51c)
        witnesses = [dict(kind='direct',consumer=BASE+0x64),dict(kind='stack',consumer=BASE+0x488)]
        with patch.object(tasks,'REVIEWED_RANGE_SHA256',hashlib.sha256(image).hexdigest()):
            result=tasks.bind_factory(image,BASE,BASE+0x150,witnesses)
            self.assertEqual(result['reviewed_start'],BASE)
            with self.assertRaisesRegex(ValueError,'range differs'):
                tasks.bind_factory(bytes([1])+image[1:],BASE,BASE+0x150,witnesses)
            with self.assertRaisesRegex(ValueError,'range differs'):
                tasks.bind_factory(image,BASE,BASE+0x150,[dict(kind='direct',consumer=BASE+0x68),witnesses[1]])

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'pinned translator required')
    def test_pinned_translation(self):
        # The test fixture helper decodes using the platform's default encoding.
        # Compare native instructions and dispatch lines, excluding its comment header.
        built = fixture.emit(self.raw,(BASE,))
        def code(text):
            return text[text.index('#include'):].rstrip('\n')
        self.assertEqual(tuple(map(code,built)),tuple(map(code,(self.source,self.dispatch))))


def memory_payload():
    raw=bytearray(128)
    def call(offset):
        return 0xeb000000 | ((CALLEE-(BASE+offset+8))//4 & 0xffffff)
    # Two callers share a task entry pointer. The second inherits R2.
    first=[0xe59f1058,0xe5902008,0xe5c25004,0xe1d930f0,0xe3a02a01,call(20),0xe12fff1e]
    second=[0xe59f1038,0xe3a00006,call(40),0xe12fff1e]
    struct.pack_into('<7I',raw,0,*first)
    struct.pack_into('<4I',raw,32,*second)
    struct.pack_into('<I',raw,96,BASE+112)
    struct.pack_into('<I',raw,112,0xe12fff1e)
    return bytes(raw)


class MemoryTaskArguments(unittest.TestCase):
    def setUp(self):
        self.raw=memory_payload()
        self.source,self.dispatch=[(HERE/n).read_text(encoding='utf-8') for n in ('memory.c','memory_dispatch.c')]
        self.known=tasks.inventory._dispatch('copy_cpu0_4',self.dispatch,self.raw,BASE)
        self.sites=list(tasks.caller_windows(self.raw,BASE,CALLEE,4))
        self.assertEqual(len(self.sites),2)

    def results(self, source, allow_memory):
        rows=tasks.emitted.certified_rows(source,self.dispatch,self.raw,BASE,self.known)
        return [tasks.certify(s,self.raw,BASE,rows,self.known,memory_setup=allow_memory) for s in self.sites]

    def test_known_and_inherited_arguments(self):
        self.assertEqual(self.results(self.source,False),[None,None])
        first,second=self.results(self.source,True)
        self.assertEqual(first['stack_size'],4096)
        self.assertIsNone(second['stack_size'])
        self.assertEqual(first['target'],second['target'])

    def test_ordinary_effects_are_required_for_each_memory_row(self):
        for old,new in [('bus_read_u32(', 'bus_read_u16('),('bus_write_u8(', 'bus_write_u16('),
                        ('(int16_t)bus_read_u16','(uint16_t)bus_read_u16')]:
            self.assertIn(old,self.source)
            self.assertIsNone(self.results(self.source.replace(old,new),True)[0])

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'pinned translator required')
    def test_pinned_memory_fixture(self):
        actual=fixture.emit(self.raw,(BASE,BASE+32))
        for a,b in zip(actual,(self.source,self.dispatch)):
            self.assertEqual(a[a.index('#include'):].rstrip('\n'),b[b.index('#include'):].rstrip('\n'))


def nested_payload():
    raw=bytearray(memory_payload())
    struct.pack_into('<I',raw,4,0xe0822004)  # ADD r2,r2,r4, followed by the store and signed load.
    return bytes(raw)


class NestedTaskArguments(unittest.TestCase):
    def test_add_before_task_size(self):
        raw=nested_payload()
        source,dispatch=[(HERE/n).read_text(encoding='utf-8') for n in ('nested.c','nested_dispatch.c')]
        known=tasks.inventory._dispatch('copy_cpu0_4',dispatch,raw,BASE)
        site=next(tasks.caller_windows(raw,BASE,CALLEE,4))
        rows=tasks.emitted.certified_rows(source,dispatch,raw,BASE,known)
        self.assertIsNone(tasks.certify(site,raw,BASE,rows,known,memory_setup=True))
        self.assertEqual(tasks.certify(site,raw,BASE,rows,known,memory_setup=True,nested=True)['stack_size'],4096)
        changed=source.replace('g_cpu.R[2] = _r_','g_cpu.R[1] = _r_',1)
        self.assertNotEqual(changed,source)
        rows=tasks.emitted.certified_rows(changed,dispatch,raw,BASE,known)
        self.assertIsNone(tasks.certify(site,raw,BASE,rows,known,memory_setup=True,nested=True))


if __name__ == '__main__':
    unittest.main()
