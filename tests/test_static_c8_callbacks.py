"""Authored literal callers and fail-closed checks for the observed C8 writer family."""
from hashlib import sha256
import os
from pathlib import Path
import struct
import unittest
from unittest.mock import patch

import test_arm9_r2_callbacks as fixture
import static_c8_callbacks as c8


BASE, SETTER = fixture.BASE, fixture.CALLEE
HERE = Path(__file__).parent/'fixtures'/'arm9-c8-callback-v1'


def payload():
    raw=bytearray(128)
    # Two separate callers: an intervening word store and adjacent setup.
    for offset,setup in ((0,[0xe59f1038,0xe584000c]),(16,[0xe59f1028])):
        pc=BASE+offset+4*len(setup)
        ops=setup+[0xeb000000 | ((SETTER-(pc+8))//4 & 0xffffff),0xe12fff1e]
        struct.pack_into('<'+'I'*len(ops),raw,offset,*ops)
    struct.pack_into('<I',raw,64,BASE+96)
    struct.pack_into('<I',raw,96,0xe12fff1e)
    return bytes(raw)


class CallbackTests(unittest.TestCase):
    def setUp(self):
        self.raw=payload()
        self.source=(HERE/'caller.c').read_text(encoding='utf-8')
        self.dispatch=(HERE/'caller_dispatch.c').read_text(encoding='utf-8')
        self.known=c8.inventory._dispatch('copy_cpu0_4',self.dispatch,self.raw,BASE)
        self.sites=list(c8.caller_windows(self.raw,BASE,SETTER,12,factory=SETTER))

    def certify(self,site,source=None,known=None):
        known=self.known if known is None else known
        rows=c8.emitted.certified_rows(source or self.source,self.dispatch,self.raw,BASE,known)
        return c8.certify(site,self.raw,BASE,rows,known)

    def test_adjacent_and_preserved_word_store(self):
        self.assertEqual([s['call']-s['load'] for s in self.sites],[8,4])
        for site in self.sites:
            self.assertEqual(self.certify(site)['target'],BASE+96)
            self.assertIsNone(self.certify(site,known=self.known-{(site['call'],'arm')}))
        self.assertIsNone(self.certify(self.sites[0],known=self.known-{(BASE+4,'arm')}))
        for old,new in [('bus_write_u32(', 'bus_write_u16('),('g_cpu.R[1] = _v_', 'g_cpu.R[0] = _v_')]:
            self.assertIn(old,self.source)
            self.assertIsNone(self.certify(self.sites[0],self.source.replace(old,new)))

    def test_mode_bounds_and_reviewed_consumer(self):
        for pointer in (BASE+97,BASE+64,BASE+128):
            raw=bytearray(self.raw)
            struct.pack_into('<I',raw,64,pointer)
            self.assertEqual(list(c8.caller_windows(raw,BASE,SETTER,12)),[])
        image=bytes(0x288)
        end=BASE+0x144
        trace=[(b'0',f'{pc:08x}'.encode(),b'ARM') for pc in range(end-20,end+1,4)]
        with patch.object(c8,'CONSUMER_SHA',sha256(image).hexdigest()):
            self.assertEqual(c8.bind_consumer(image,BASE,trace),end)
            for altered,log in [(image[:-1]+b'X',trace),(image,trace[:-1]),(image,trace[:-1]+[(b'0',trace[-1][1],b'Thumb')])]:
                with self.assertRaises(ValueError):
                    c8.bind_consumer(altered,BASE,log)

    def test_missing_and_wrong_setter(self):
        image=bytearray(128)
        with self.assertRaisesRegex(ValueError,'setter differs'):
            c8.bind_emission(None,dict(images=[dict(load=BASE)]),image,BASE+64,BASE)
        image[:12]=c8.SETTER
        with self.assertRaisesRegex(ValueError,'emission differs'):
            c8.bind_emission(None,dict(images=[dict(load=BASE)],extra_banks=[]),image,BASE+64,BASE)

    @unittest.skipUnless(os.environ.get('IVALICE_CALLBACK_TEST_TRANSLATOR'),'requires pinned translator')
    def test_pinned_authored_output(self):
        output=fixture.emit(self.raw,[BASE,BASE+16])
        for generated, expected in zip(output,(self.source,self.dispatch)):
            self.assertEqual(generated[generated.index('#include'):].rstrip('\n'),
                             expected[expected.index('#include'):].rstrip('\n'))


if __name__=='__main__':
    unittest.main()
