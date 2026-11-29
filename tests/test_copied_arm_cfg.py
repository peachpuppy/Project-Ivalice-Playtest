"""Authored ARM copy with a branch over a literal and an internal function."""
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import copied_arm_cfg as cfg
import add_private_wram_bank as writer

BASE=0x1000
WORDS=(0xe59f0004,0xea000001,0,0xdeadbeef,0xeb000002,0xe12fff1e,0,0,0xe3a00001,0xe8bd8000)
EXPECTED={(BASE+i,'arm') for i in (0,4,16,20,32,36)}


def fixture():
    raw=struct.pack('<10I',*WORDS);rows=[]
    for i,op in enumerate(('ldr','b','and','data','bl','bx','and','and','mov','ldm')):
        rows.append(dict(pc=BASE+4*i,raw=WORDS[i],op=op,cond=14,undefined=0,call=op=='bl',
                         indirect=op in ('bx','ldm'),ret=op in ('bx','ldm'),pcwrite=op in ('b','bx','ldm'),
                         target={1:BASE+16,4:BASE+32}.get(i,0),regs=0x8000 if op=='ldm' else 0,
                         mrn=15,brn=13,rd=0,pre=1,wb=0,mreg=0,byte=0,add=1,moffset=4))
    return raw,rows


class CopiedCfgTests(unittest.TestCase):
    def test_branch_call_return_and_literal(self):
        raw,rows=fixture()
        self.assertEqual(cfg.closure(raw,BASE,BASE,rows,set()),(EXPECTED,set()))
        known={(BASE+32,'arm')}
        self.assertEqual(cfg.closure(raw,BASE,BASE,rows,known),(EXPECTED-{(BASE+32,'arm'),(BASE+36,'arm')},set()))
        with self.assertRaisesRegex(ValueError,'missing observed'):
            cfg.closure(raw,BASE,BASE,rows,{(BASE,'arm')})

    def test_unresolved_transfer_and_literal_conflict(self):
        raw,rows=fixture()
        for word,op,not_return in [(0xe12fff13,'bx',True),(0xe8b18000,'ldm',False),(0xe1200070,'bkpt',True)]:
            prefix=struct.pack('<I',word)+raw[4:]
            bad=[dict(rows[0],raw=word,op=op,pcwrite=True,ret=not not_return,regs=0x8000),*rows[1:]]
            with self.assertRaisesRegex(ValueError,'unresolved|unsupported'):
                cfg.closure(prefix,BASE,BASE,bad,set())
        # The load names a real return instruction as its literal. Reject both roles.
        raw=struct.pack('<I',0xe59f000c)+raw[4:]
        rows[0].update(raw=0xe59f000c,moffset=12)
        with self.assertRaisesRegex(ValueError,'literal also reachable'):
            cfg.closure(raw,BASE,BASE,rows,set())

    def test_unregistered_external_call(self):
        raw,rows=fixture()
        target=BASE+0x100
        branch=0xeb000000|((target-(BASE+16+8))//4)
        raw=raw[:16]+struct.pack('<I',branch)+raw[20:];rows[4].update(raw=branch,target=target)
        self.assertEqual(cfg.closure(raw,BASE,BASE,rows,set())[1],{(target,'arm')})
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);decoder=root/'authored-decoder';decoder.write_bytes(b'fixture')
            row=dict(pc=BASE,source_start=0x3000,runtime_start=BASE)
            with patch.object(cfg,'decoder_reader',return_value=lambda pc,n:rows):
                with self.assertRaisesRegex(ValueError,'unregistered'):
                    cfg.plan(root,dict(images=[dict(load=0x3000)]),row,raw,bytes(128),[],decoder)

    @unittest.skipUnless(os.getenv('IVALICE_ARM_CFG_DECODER'),'optional project decoder')
    def test_project_decoder(self):
        decoder=Path(os.environ['IVALICE_ARM_CFG_DECODER']);raw,_=fixture()
        with tempfile.TemporaryDirectory() as folder:
            result,digest=cfg.plan(Path(folder),dict(images=[dict(load=BASE)]),
                                   dict(pc=BASE,runtime_start=BASE,source_start=BASE),raw,raw,[],decoder)
            unknown=struct.pack('<II',0xe12fff13,0xe12fff1e)
            with self.assertRaisesRegex(ValueError,'unresolved'):
                cfg.plan(Path(folder),dict(images=[dict(load=BASE)]),
                         dict(pc=BASE,runtime_start=BASE,source_start=BASE),unknown,unknown,[],decoder)
        self.assertEqual(result,EXPECTED);self.assertEqual(digest,hashlib.sha256(decoder.read_bytes()).hexdigest())


class CopiedStopPreviewTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.package = self.root/'package'
        self.run = self.package/'run'
        self.run.mkdir(parents=True)
        self.raw, self.rows = fixture()
        self.decoder = self.root/'decoder'
        self.decoder.write_bytes(b'authored decoder stand-in')
        self.receipt = dict(pc=BASE,cpu=0,thumb=0,runtime_start=BASE,source_start=0x3000,size=len(self.raw))
        self.write('native-copy.json',self.receipt)
        self.write('process.json',dict(status='RETURNED',exit=86))
        (self.run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=0 pc=00001000 mode=ARM\n')
        (self.package/'image0.bin').write_bytes(self.raw)
        (self.package/'preparation.json').write_text(json.dumps(dict(images=[dict(load=0x3000,bytes=len(self.raw))])))

    def write(self,name,data):
        (self.run/name).write_text(json.dumps(data))

    def cli(self,*options):
        argv = ['copy-preparer','--run',str(self.run),'--copied-arm-cfg',str(self.decoder),'--plan-only',*options]
        stdout = io.StringIO()
        with patch.object(sys,'argv',argv), patch.object(writer,'DEFAULT_ROOT',self.root), redirect_stdout(stdout), \
             patch.object(writer,'activity',side_effect=AssertionError('preview entered writer activity')), \
             patch.object(writer.subprocess,'check_output',side_effect=AssertionError('preview requested a translator')):
            writer.main()
        return json.loads(stdout.getvalue())

    def test_preview_from_run_matches_disjoint_cfg_entries_without_writing(self):
        def snapshot():
            return {p:p.read_bytes() for p in self.root.rglob('*') if p.is_file()}
        before = snapshot()
        with patch.object(cfg,'decoder_reader',return_value=lambda pc,n:self.rows):
            report = self.cli()
        self.assertEqual(report['status'],'PLAN_ONLY')
        self.assertEqual(report['entries'],sorted(pc for pc,_ in EXPECTED))
        self.assertEqual(report['entry_count'],len(EXPECTED))
        for key,data in [('source_sha256',self.raw),('copy_sha256',self.raw),('decoder_sha256',self.decoder.read_bytes()),
                         ('evidence_sha256',(self.run/'native-copy.json').read_bytes())]:
            self.assertEqual(report[key],hashlib.sha256(data).hexdigest())
        self.assertEqual(snapshot(),before)

    def test_incomplete_mismatched_or_thumb_stop_has_no_plan(self):
        for status,thumb,mode,pc,error in [('RUNNING',0,'ARM',BASE,'completed native stop'),
                ('RETURNED',0,'ARM',BASE+4,'differs from native frontier'),
                ('RETURNED',1,'Thumb',BASE,'requires an ARM9 ARM')]:
            self.write('process.json',dict(status=status,exit=86))
            self.write('native-copy.json',dict(self.receipt,pc=pc,thumb=thumb))
            (self.run/'stderr.log').write_text(f'DEV_BOOT_STOP reason=missing native code cpu=0 pc=00001000 mode={mode}\n')
            errors = io.StringIO()
            with self.subTest(error=error), redirect_stderr(errors), self.assertRaises(SystemExit) as failed:
                self.cli()
            self.assertEqual(failed.exception.code,1)
            self.assertIn(error,errors.getvalue())

    def test_preview_rejects_changed_evidence(self):
        def change_receipt(pc,n):
            self.write('native-copy.json',dict(self.receipt,source_start=0x4000))
            return self.rows
        errors = io.StringIO()
        with patch.object(cfg,'decoder_reader',return_value=change_receipt), redirect_stderr(errors), self.assertRaises(SystemExit):
            self.cli()
        self.assertIn('evidence changed',errors.getvalue())


if __name__=='__main__':unittest.main()
