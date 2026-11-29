"""Fictional setters, a paired ARM writer and mutations that split the two object fields."""
import hashlib
import os
from pathlib import Path
import struct
import unittest
from unittest.mock import patch

import test_arm9_r2_callbacks as fixture
import static_paired_task_fields as paired


BASE, SETTER44 = fixture.BASE, fixture.CALLEE
SETTER48 = SETTER44+8
HERE = Path(__file__).parent/'fixtures'/'arm9-paired-task-fields-v1'


def payload():
    raw = bytearray(128)
    for off, setter, literal, target in [(0,SETTER44,64,96),(12,SETTER48,68,108)]:
        call = 0xeb000000 | (((setter-(BASE+off+16))//4) & 0xffffff)
        struct.pack_into('<3I',raw,off,0xe59f1000 | (literal-off-8),0xe1a00006,call)
        struct.pack_into('<I',raw,literal,BASE+target)
        struct.pack_into('<I',raw,target,0xe12fff1e)
    struct.pack_into('<I',raw,24,0xe12fff1e)
    return bytes(raw)


class PairedTaskFields(unittest.TestCase):
    def setUp(self):
        self.raw = payload()
        self.image = bytearray(160)
        struct.pack_into('<4I',self.image,0,0xe5801044,0xe12fff1e,0xe5801048,0xe12fff1e)
        self.family = dict(setter44=SETTER44,setter48=SETTER48)
        self.source,self.dispatch = [(HERE/name).read_text() for name in ('pair.c','pair_dispatch.c')]
        self.known = paired.fields.inventory._dispatch('copy_cpu0_4',self.dispatch,self.raw,BASE)
        self.sites, = self.windows()

    def windows(self,raw=None,image=None,family=None):
        return list(paired.paired_windows(self.raw if raw is None else raw, BASE,
                                          self.image if image is None else image, SETTER44, family or self.family))

    def certify(self,source=None,known=None):
        rows = paired.fields.emitted.certified_rows(source or self.source,self.dispatch,self.raw,BASE,self.known)
        return paired.certified_pair(self.sites,self.raw,BASE,rows,self.known if known is None else known)

    def test_two_fields_require_the_same_registered_object_and_both_return_paths(self):
        self.assertEqual([(s['object_register'],s['setter'],s['target']) for s in self.sites],
                         [(6,SETTER44,BASE+96),(6,SETTER48,BASE+108)])
        self.assertTrue(self.certify())
        for offset in range(0,24,4):
            with self.subTest(missing=offset):
                self.assertFalse(self.certify(known=self.known-{(BASE+offset,'arm')}))
        for old,new in [('g_cpu.R[1] = _v_', 'g_cpu.R[2] = _v_'),
                        ('runtime_link_fallthrough(&_lnk_0201800C_f)',
                         'runtime_link_fallthrough(&_lnk_02018018_f)'),
                        ('runtime_call_cancel_return(0x0201800Cu)','runtime_call_cancel_return(0x02018018u)'),
                        ('runtime_link_call(&_lnk_02018014_c)', 'runtime_link_call(&_lnk_02018008_c)')]:
            self.assertIn(old,self.source)
            self.assertFalse(self.certify(source=self.source.replace(old,new)))

    def test_swapped_fields_disjoint_objects_and_cross_field_literals_are_refused(self):
        words = list(struct.unpack('<32I',self.raw))
        for index,word in [(2,words[2]+2),(5,words[5]-2),(4,0xe1a00007),(0,0xe59f103c),
                           (16,BASE+12),(17,BASE+8),(16,BASE+68),(17,BASE+96),(17,BASE+109)]:
            changed = words.copy()
            changed[index] = word
            with self.subTest(index=index,word=word):
                self.assertEqual(self.windows(struct.pack('<32I',*changed)),[])
        swapped = dict(setter44=SETTER48,setter48=SETTER44)
        self.assertEqual(self.windows(family=swapped),[])
        image = self.image.copy()
        image[0] = 0x48
        self.assertEqual(self.windows(image=image),[])

    def test_observed_field_binds_first_consumer_and_exact_pair_of_stores(self):
        # The production fingerprint covers a reviewed resident range. This
        # independent authored image exercises address, byte and field binding.
        anchor = dict(consumer=SETTER44+64+0x2c,setter=SETTER48)
        self.image[64:128] = bytes(range(64))
        signature = hashlib.sha256(self.image[64:128]).hexdigest()
        with patch.object(paired,'SCHEDULER_SHA256',signature):
            family = paired.bind_scheduler(self.image,SETTER44,anchor)
            self.assertEqual(family['consumer44'],SETTER44+64)
            self.assertEqual(family['consumer48'],anchor['consumer'])
            moved = dict(anchor,consumer=anchor['consumer']+4)
            with self.assertRaisesRegex(ValueError,'scheduler'):
                paired.bind_scheduler(self.image,SETTER44,moved)
            self.image[0] = 0x48
            with self.assertRaisesRegex(ValueError,'setters'):
                paired.bind_scheduler(self.image,SETTER44,anchor)
            self.image[64] ^= 1
            with self.assertRaisesRegex(ValueError,'scheduler'):
                paired.bind_scheduler(self.image,SETTER44,anchor)

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'pinned translator required')
    def test_pinned_translation_of_authored_pair(self):
        built = fixture.emit(self.raw,(BASE,))
        for actual, expected in zip(built,(self.source,self.dispatch)):
            self.assertEqual(actual[actual.index('#include'):].rstrip(),expected.rstrip())


if __name__ == '__main__':
    unittest.main()
