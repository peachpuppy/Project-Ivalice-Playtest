"""Authored-only independent reference, graph and path-policy controls."""
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from arm9_init_reference import condition,evaluate,shift_carry
from prepare_authored_init import authored,blocks,ENTRY,STOP,DEST
from arm9_memory_probe import private_paths
from arm9_init_probe import verify_generated


class InitializationTests(unittest.TestCase):
    def test_closed_form_loop(self):
        rows,image=authored();trace=io.BytesIO()
        result=evaluate(rows,[],ENTRY,STOP,0,image,ENTRY,trace=trace)
        self.assertEqual(result['write_ranges'],[[DEST,256]])
        self.assertEqual(result['write_bytes'],[[DEST+i,0] for i in range(256)])
        self.assertEqual(result['counts']['memory_writes'],64)
        self.assertEqual(result['counts']['instructions'],199)
        self.assertEqual(len(trace.getvalue()),199*68)
        self.assertEqual(result['registers'][:4],[DEST+256,DEST+256,0,7])
        self.assertEqual(result['flags'],0x600000DF)
        self.assertEqual(result['registers'][13:],[0x023FF000,STOP,STOP])

    def test_empty_range_preserves_memory(self):
        rows,image=authored();struct.pack_into('<I',image,68,DEST)
        result=evaluate(rows,[],ENTRY,STOP,0,image,ENTRY)
        self.assertEqual(result['write_bytes'],[])
        self.assertEqual(result['counts']['instructions'],7)

    def test_flags_and_condition_table(self):
        for flags in range(16):
            n,z,c,v=(bool(flags&b) for b in (8,4,2,1))
            expected=[z,not z,c,not c,n,not n,v,not v,c and not z,not c or z,n==v,n!=v,not z and n==v,z or n!=v,True,False]
            self.assertEqual([condition(i,flags<<28) for i in range(16)],expected)
        regs=[0]*16;regs[0]=0x80000001
        # Authored MOVS r1,r0,LSR #32 and RRX carry edge.
        self.assertEqual(shift_carry(0xE1B01020,regs,0),(0,1))
        self.assertEqual(shift_carry(0xE1B01060,regs,0x20000000),(0xC0000000,1))

    def test_reference_rejects_dependencies_services_and_limit(self):
        rows,image=authored()
        with self.assertRaisesRegex(ValueError,'budget'):evaluate(rows,[],ENTRY,STOP,0,image,ENTRY,step_limit=8)
        for word,reason in [(0xE1A00001,'initial register'),(0xEE070F9A,'hardware/unsupported'),(0xEB000000,'unknown call')]:
            with self.subTest(reason=reason),self.assertRaisesRegex(ValueError,reason):
                evaluate([{'pc':ENTRY,'raw':word}],[],ENTRY,ENTRY+4,0,b'',ENTRY)
        struct.pack_into('<I',image,64,0x04000000)
        struct.pack_into('<I',image,68,0x04000004)
        with self.assertRaisesRegex(ValueError,'hardware'):evaluate(rows,[],ENTRY,STOP,0,image,ENTRY)

    def test_graph_ownership_and_unknown_targets(self):
        rows,_=authored();bodies,edges=blocks(rows,ENTRY,STOP)
        self.assertEqual(sum(map(len,bodies.values())),8)
        self.assertEqual(len(bodies),4)
        self.assertIn((ENTRY+28,STOP),edges)
        for body,reason in [(rows[:-1],'branch outside'),(rows+[rows[0]],'invalid region')]:
            with self.assertRaisesRegex(ValueError,reason):blocks(body,ENTRY,STOP)
        with self.assertRaisesRegex(ValueError,'calls'):blocks([{'pc':ENTRY,'raw':0xEB000000}],ENTRY,ENTRY+4)
        # A conditionally skipped hardware op must still fail static admission.
        for word in (0x0E070F9A,0xE12FFF1E,0xE590F000,0xE1A0D000):
            with self.subTest(word=word),self.assertRaisesRegex(ValueError,'unadmitted'):
                blocks([{'pc':ENTRY,'raw':word}],ENTRY,ENTRY+4)

    def test_private_ancestor_root_cannot_admit_repo(self):
        repo=Path(__file__).resolve().parents[1]
        with self.assertRaises(RuntimeError):private_paths(repo.parent,[repo/'dummy-init-output'])

    def test_multi_block_provenance_rejects_changed_bytes_and_services(self):
        rows,_=authored();bodies,_=blocks(rows,ENTRY,STOP)
        body='\n'.join('/* {0:08X} {0:08x} A authored */'.format(r['pc']) for r in rows)
        arrays=[]
        for i,(pc,words) in enumerate(bodies.items()):
            values=','.join('0x{:02X}u'.format(b) for w in words for b in struct.pack('<I',w))
            arrays.append('static const uint8_t b{0}_bytes[] = {{{1}}};\nstatic const NdsStaticValidation b{0} = {{0x{2:X}u, {3}u, 0}};'.format(i,values,pc,4*len(words)))
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp);c=folder/'native_arm9_init.c';dispatch=folder/'native_arm9_init_dispatch.c'
            c.write_text(body);dispatch.write_text('\n'.join(arrays));verify_generated(folder,bodies)
            dispatch.write_text('\n'.join(arrays).replace('0x38u','0x39u',1))
            with self.assertRaisesRegex(RuntimeError,'byte provenance'):verify_generated(folder,bodies)
            dispatch.write_text('\n'.join(arrays));c.write_text(body+'\nruntime_swi(0);')
            with self.assertRaisesRegex(RuntimeError,'service'):verify_generated(folder,bodies)


if __name__=='__main__':unittest.main()
