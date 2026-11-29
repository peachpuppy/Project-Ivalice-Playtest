"""Authored regressions from the second independent IPC review; no private I/O."""
import csv
from copy import deepcopy
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import certify_arm9_ipc_entry as cert
from arm9_init_reference import evaluate
from ipc_reference import IpcReference,parameter_seed
from native_probe_paths import native_init_executable
from test_arm9_review_regressions import processor_fixture


class IpcReviewTests(unittest.TestCase):
    def test_later_conditional_ime_enable_invalidates_final_state(self):
        edges={0:[1],1:[2,4],2:[3],3:[5],4:[5]}
        self.assertEqual(cert.final_ime_values(edges,0,5,{0:(0,False),4:(1,False)}),{0,1})
        self.assertEqual(cert.final_ime_values(edges,0,5,{0:(0,False),4:(None,False)}),{0,None})
        self.assertEqual(cert.final_ime_values(edges,0,6,{0:(0,False),4:(1,False),5:(0,False)}),set())
        edges[5]=[6]
        self.assertEqual(cert.final_ime_values(edges,0,6,{0:(0,False),4:(1,False),5:(0,False)}),{0})

    def test_full_certificate_rejects_branch_enable_with_real_prefix_checks(self):
        for later_value in (1,0):
            with self.subTest(later_value=later_value):
                image,rows,route,_=processor_fixture();image=bytearray(image);b=0x02000000;stop=b+48
                words=[(16,0xe59f0268,'ldr'),(20,0xe3a01000,'mov'),(24,0xe5801000,'str'),
                       (28,0x0a000001,'b'),(32,0xea000002,'b'),(40,0xe3a01000|later_value,'mov'),(44,0xe5801000,'str')]
                for off,w,op in words:rows[b+off]={'pc':b+off,'raw':w,'op':op}
                for pc,row in rows.items():struct.pack_into('<I',image,pc-b,row['raw'])
                struct.pack_into('<I',image,0x280,0x04000208)
                route['entry']['visited'] += [b+o for o,w,op in words]
                stream=io.StringIO();writer=csv.DictWriter(stream,fieldnames=['pc','raw','op'],delimiter='\t');writer.writeheader();writer.writerows(rows.values())
                texts={'run/result.json':json.dumps({'native_verified':True,'executable_sha256':'dummy'}),
                       'analysis':json.dumps({'entry':stop}),'route':json.dumps(route),
                       'run/loader-reference-private.json':json.dumps({'cases':[{'reads':[]}]})};outputs={}
                class MemoryPath:
                    def __init__(self,name):self.name=name
                    def __truediv__(self,other):return MemoryPath(self.name+'/'+other)
                    def read_text(self):return texts[self.name]
                    def read_bytes(self):return bytes(image)
                    def open(self):return io.StringIO(stream.getvalue())
                    def exists(self):return False
                    def mkdir(self,**kw):pass
                    def write_text(self,value):outputs[self.name]=value
                args=SimpleNamespace(**{n:MemoryPath(n) for n in ('private_root','run','analysis','route','decoded','out')},candidate=None)
                with patch.object(cert,'private_paths'),patch.object(cert,'digest',return_value='dummy'),patch.object(cert,'native_init_executable',return_value=MemoryPath('exe')):
                    if later_value:
                        with self.assertRaisesRegex(ValueError,'final IME state'):cert.certify(args)
                        self.assertEqual(outputs,{})
                    else:
                        cert.certify(args);record=json.loads(outputs['out/ime-certificate-private.json'])
                        self.assertEqual(record['final_ime_values'],[0]);self.assertEqual(len(record['helper_effects']),4)

    def test_halfword_io_truncates_before_oracle_and_trace(self):
        pc=0x02010000;model=IpcReference(parameter_seed(0));seen=[]
        def io_write(a,w,v):seen.append(v);model.access(0,a,w,v);return True
        result=evaluate([{'pc':pc,'raw':0xe1c120b0}],[],pc,pc+4,[],b'',pc,
                        initial_regs={1:0x04000184,2:0xffffc408},io_write=io_write)
        self.assertEqual(seen,[0xc408]);self.assertEqual(model.trace[0][4],0xc408)
        self.assertEqual(result['write_bytes'],[])

    def test_invalid_seeds_fail_before_construction(self):
        for key,value in [('known',0),('count',[17,0]),('head',[16,0]),('control',[1,0]),
                          ('master_enable',[2,0]),('queue',[[0]*15,[0]*16]),('last_received',[-1,0])]:
            with self.subTest(key=key):
                seed=parameter_seed(0);seed[key]=value;before=deepcopy(seed)
                with self.assertRaises(ValueError):IpcReference(seed)
                self.assertEqual(seed,before)

    def test_budget_and_unsupported_operations_are_atomic(self):
        for operation in ('budget','port','width','cpu','reserved'):
            m=IpcReference(parameter_seed(0))
            if operation=='budget':m.s['events']=m.s['event_limit']
            before=deepcopy((m.s,m.queues,m.trace))
            args={'budget':(0,0x04000184,2,0xc408),'port':(0,0x04000186,2,0),
                  'width':(0,0x04000184,4,0),'cpu':(2,0x04000184,2,0),'reserved':(0,0x04000184,2,0x10)}[operation]
            with self.assertRaises(ValueError):m.access(*args)
            self.assertEqual((m.s,m.queues,m.trace),before)

    def test_artifact_lookup_prepares_windows_and_linux_paths(self):
        for relative in ('cmake-build/Release/native_init_test.exe','cmake-build/native_init_test','cmake-build/Release/native_init_test'):
            with self.subTest(relative=relative),tempfile.TemporaryDirectory() as folder:
                root=Path(folder);artifact=root/relative;artifact.parent.mkdir(parents=True);artifact.write_bytes(b'authored placeholder')
                self.assertEqual(native_init_executable(root),artifact)
                alternate=root/('cmake-build/native_init_test' if relative.endswith('.exe') else 'cmake-build/Release/native_init_test.exe')
                alternate.parent.mkdir(parents=True,exist_ok=True);alternate.write_bytes(b'authored alternate')
                with self.assertRaisesRegex(ValueError,'unambiguous'):native_init_executable(root)
                alternate.unlink()
                # A missing known artifact is also rejected, with no host guess.
                artifact.unlink()
                with self.assertRaisesRegex(ValueError,'unambiguous'):native_init_executable(root)
