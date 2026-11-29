"""Public authored source, framing, entry and no-launch controls only."""
import contextlib
import copy
import hashlib
import io
import json
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest import mock
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'));sys.path.insert(0,str(ROOT/'tests'))
import post_classification_profile as profile
import prepare_native_post_classification as preparation
import check_native_post_classification as metadata
import run_native_post_classification as runner
import prepare_authored_post_classification as authored
import result_classification_attempt as control
from test_result_classification_package import classification_transcript,authored_approved,authored_control

def context(token='e'*64):return {'inherited':authored_approved(),'profile':profile.authored()[2],'manifest_sha256':token}
def witness(v,stage,key,token):
    fields=['version','destination','r','known','cpsr','flags','steps','memory','cycles','compiled','path','now','turns','deadline','next','remaining','q','pending','events','journal']
    text='NATIVE_POST_WITNESS stage=%s manifest=%s case=%d first=%d quantum=%d fixture=%d'%(stage,token,*key)
    for n in fields:
        values=v[n] if type(v[n]) is list else [v[n]]
        text+=' '+n+'='+','.join('%08x'%x if n in ('r','known','cpsr','flags','path') else str(x) for x in values)
    return text
def transcript(ctx,cv_known=0,cv_raw=0,nonzero=1):
    lines=[];p=ctx['profile'];index=0
    for line in classification_transcript(ctx['inherited']).decode().splitlines():
        lines.append(line)
        if not line.startswith('NATIVE_RESULT_CLASSIFICATION_CASE_PASS '):continue
        nums=list(map(int,re.findall(r'=([0-9]+)',line)));c,f,q,fixture,_,_,_,history,now,deadline,s0,s1,_=nums;key=(c,f,q,fixture)
        route=index%5;index+=1;r=[0]*16;r[0]=nonzero if route>=3 else 0;r[6]=r[0];r[15]=p['entry'][r[0]!=0]
        r[9]=int(route==0);r[8]=int(route in (1,3));r[1]=r[7]=0x1504;r[11]=0xabcd;r[13]=0x1800;r[14]=0x1700
        classification_nz=(r[0]&0x80000000)|(0x40000000 if not r[0] else 0)
        H={'version':1,'destination':6,'r':r,'known':0xffff,'cpsr':classification_nz|cv_raw|0xdf,'flags':0xc0000000|cv_known,'steps':[s0,s1],
            'memory':[5,6],'cycles':[19,29],'compiled':[43,47],'path':[0xc20f4d84,0x87654321],
            'now':now,'turns':37,'deadline':deadline,'next':0,'remaining':0,'q':[q,q],'pending':1,'events':0,'journal':[history,512]}
        roles=profile.path_indices(int(route>=3),r[9],r[8]);N=len(roles);early=N==2;store=int(2 in roles);events=0 if early else 2
        E=copy.deepcopy(H);E['steps'][0]+=N;E['memory'][0]+=store;E['cycles'][0]+=N;E['compiled'][0]+=N
        E['now']+=N;E['turns']+=N;E['remaining']=(q-N%q)%q;E['journal'][0]+=events
        operand=r[9 if early else 8];flags=(operand&0x80000000)|(0x40000000 if not operand else 0)|0x20000000
        status=(H['cpsr']&~0xf0000000)|flags;E['flags']=0xf0000000;E['cpsr']=status
        if not early:
            mask=0xc0 if 6 in roles else 0x80;temp=status&~mask
            E['r'][2]=status;E['r'][3]=temp;E['r'][0]=status&mask;E['r'][14]=p['pc'][6 if 6 in roles else 8]+4;E['cpsr']=(status&~255)|(temp&255)
        E['r'][15]=p['stop'][int(not early)]
        for role in roles:E['path'][0]=((E['path'][0]^p['pc'][role])*16777619)&0xffffffff
        lines += [witness(H,'input',key,ctx['manifest_sha256']),
            'NATIVE_POST_CLASSIFICATION_ENTRY_PASS case=%d first=%d quantum=%d fixture=%d old=221 history=%d now=%d deadline=%d pending=1'%(*key,history,now,deadline),
            witness(E,'exit',key,ctx['manifest_sha256']),
            'NATIVE_POST_CLASSIFICATION_CASE_PASS case=%d first=%d quantum=%d fixture=%d retired=%d data=%d events=%d history=%d now=%d deadline=%d cpu0_steps=%d cpu1_steps=%d witness=full pending=1'%(*key,N,store,events,history+events,now+N,deadline,s0+N,s1)]
    return ('\n'.join(lines+[runner.FINAL])+'\n').encode()

class PostTests(unittest.TestCase):
    def test_checked_route_policy_pin_and_raw_build_identity_are_separate(self):
        raw=(ROOT/'runtime/ivalice_native_arm_bridge.c').read_bytes();authored.checked_route_policy(raw)
        authored.checked_route_policy(raw.replace(b'\r\n',b'\n').replace(b'\n',b'\r\n'))
        for old,new in ((b'if(io(a))',b'if(1)'),(b'0x04000180',b'0x08000180'),(b'write_bus(uint32_t a',b'write_bus(uint32_t b')):
            changed=raw.replace(old,new,1);self.assertNotEqual(changed,raw)
            with self.assertRaises(ValueError):authored.checked_route_policy(changed)
    def test_fresh_producer_invariants_and_partial_CV_support(self):
        ctx=context()
        for known in (0,0x10000000,0x20000000,0x30000000):
            for bits in (0,0x10000000,0x20000000,0x30000000):
                for value in (1,0x80000000,0xffffffff):
                    rows=runner.exact_outcomes(transcript(ctx,known,bits,value),ctx)
                    self.assertEqual({v['flags'] for v in rows['witnesses'] if v['stage']=='input'},{0xc0000000|known})
        lines=transcript(ctx).decode().splitlines();at=next(i for i,v in enumerate(lines) if v.startswith('NATIVE_POST_WITNESS'))
        H=runner.witness_row(lines[at],ctx['manifest_sha256']);key=(H['case'],H['first'],H['quantum'],H['fixture'])
        changes=[]
        for bit in (0x80000000,0x40000000):
            bad=copy.deepcopy(H);bad['cpsr']^=bit;changes.append((bad,'producer NZ'))
            bad=copy.deepcopy(H);bad['flags']&=~bit;changes.append((bad,'producer NZ'))
        for bit in (0,6,13,14,15):
            bad=copy.deepcopy(H);bad['known']&=~(1<<bit);changes.append((bad,'producer required'))
        for bit in (0x100,0x20,1,0x80):
            bad=copy.deepcopy(H);bad['cpsr']^=bit;changes.append((bad,'modeled CPSR'))
        for cpu in (0,1):
            for value in (0,17):
                bad=copy.deepcopy(H);bad['q'][cpu]=value;changes.append((bad,'quantum range'))
        for bad,message in changes:
            changed=list(lines);changed[at]=witness(bad,'input',key,ctx['manifest_sha256'])
            with self.assertRaisesRegex(ValueError,message):runner.exact_outcomes(('\n'.join(changed)+'\n').encode(),ctx)
        self.assertEqual(len(changes),17)
    def test_fixed25_source_and_path_families(self):
        r,old,p=profile.authored();self.assertEqual(len(p['pc']),21);self.assertEqual(len(p['edges']),23)
        self.assertEqual([len(profile.path_indices(*v)) for v in ((0,1,1),(1,0,0),(1,0,1),(0,0,0),(0,0,1))],[2,10,11,13,14])
        for i in range(25):
            bad=copy.deepcopy(r);bad['facts'][i]['word']^=1
            with self.assertRaises(ValueError):profile.derive(bad,old)
        for cap in (4,24,26,32):
            bad=copy.deepcopy(r);bad['static_facts_cumulative']=cap
            with self.assertRaises(ValueError):profile.derive(bad,old)
    def test_complete_new_framing_and_preserved_historical_parser(self):
        ctx=context();raw=transcript(ctx);rows=runner.exact_outcomes(raw,ctx)
        self.assertEqual(len(raw.splitlines()),694);self.assertEqual(len(rows['post']),48);self.assertEqual(len(rows['witnesses']),96)
        self.assertEqual({v[4] for v in rows['post']},{2,10,11,13,14})
        changed=[raw[:-1],raw+b'extra\n',raw.replace(b'stage=input',b'stage=exit',1),raw.replace(b'manifest='+b'e'*64,b'manifest='+b'a'*64,1),
            raw.replace(b'known=0000ffff',b'known=00000000',1),raw.replace(b'flags=f0000000',b'flags=c0000000',1),
            raw.replace(b'version=1',b'version=2',1),raw.replace(b'compiled=45,47',b'compiled=46,47',1),
            raw.replace(b'path=72134cb8',b'path=72134cb9',1),raw.replace(b',512',b',511',1)]
        # Every negative must actually change the authored record.
        self.assertTrue(all(v!=raw for v in changed))
        for value in changed:self.assertFalse(runner.assessment(value,0,False,True,ctx)[0])
        for k,v in ((1,False),(0,True),(86,False)):self.assertFalse(runner.assessment(raw,k,v,True,ctx)[0])
        lines=raw.splitlines(keepends=True);i=next(i for i,v in enumerate(lines) if v.startswith(b'NATIVE_POST_WITNESS'))
        for mutated in (lines[:i]+lines[i+1:],lines[:i]+[lines[i]]+lines[i:],lines[:i]+[lines[i+1],lines[i]]+lines[i+2:]):
            self.assertFalse(runner.assessment(b''.join(mutated),0,False,True,ctx)[0])
    def test_pointer_free_witness_and_scalar_mutation(self):
        raw=transcript(context());line=next(v for v in raw.decode().splitlines() if v.startswith('NATIVE_POST_WITNESS'))
        self.assertEqual(runner.witness_row(line,'e'*64)['r'][15],0x1008)
        for wrong in (line+' pointer=1',line.replace('version=1','version=01'),line.replace('known=0000ffff','known=10000ffff'),line.replace('steps=', 'steps=18446744073709551616,',1)):
            with self.assertRaises(ValueError):runner.witness_row(wrong,'e'*64)
    def test_disabled_guarded_xml_and_metadata(self):
        from test_native_record_clear import authored_compiler_project
        raw=authored_compiler_project(['C:/authored/only.c'],'e'*64).replace(b'IVNC_',b'IVNP_')
        preparation.validate_guarded_entry(raw,'e'*64)
        with self.assertRaises(ValueError):preparation.validate_disabled_entry(raw,'e'*64)
        value=metadata.admission({},'e'*64,Path('authored.exe'),control=authored_control())
        self.assertEqual(value['live_gate'],'UNSATISFIED');self.assertEqual(value['run_permission'],'OFF');self.assertFalse(value['original_run_authorized'])
    def fixture(self,directory):
        root=Path(directory).resolve();out=root/'candidate';authority=control.initialize_new_candidate(out)
        exe=out/'authored.exe';exe.write_bytes(b'authored dummy, never executed');manifest=out/preparation.MANIFEST
        manifest.write_text(json.dumps({'attempt_control':authority}));token=hashlib.sha256(manifest.read_bytes()).hexdigest();checked={str(exe):hashlib.sha256(exe.read_bytes()).hexdigest()}
        admission=out/'admission-frozen-private.json';admission.write_text(json.dumps(metadata.admission(checked,token,exe,'guarded',authority)))
        args=SimpleNamespace(private_root=root,experiment=out,source=root,entry_gate='guarded',run=False,reviewed_admission_sha256=hashlib.sha256(admission.read_bytes()).hexdigest())
        return args,(exe,checked,token,context(token))
    def test_default_metadata_cannot_launch_and_mock_one_attempt(self):
        with TemporaryDirectory() as directory:
            args,binding=self.fixture(directory)
            with mock.patch.object(preparation,'verify',return_value=binding),mock.patch.object(runner.subprocess,'run',side_effect=AssertionError('no launch')) as launch,mock.patch('builtins.print'):
                runner.execute(args);self.assertEqual(launch.call_count,0)
            args.run=True
            def authored_mock(command,**kwargs):
                self.assertTrue((args.experiment/'execution-seal-private.json').is_file());self.assertEqual(sync.call_count,1)
                self.assertEqual(command,[str(binding[0]),runner.ENTRY_ARGUMENT,binding[2]])
                kwargs['stdout'].write(transcript(binding[3]));return SimpleNamespace(returncode=0)
            with mock.patch.object(preparation,'verify',return_value=binding),mock.patch.object(runner.subprocess,'run',side_effect=authored_mock) as launch, \
                 mock.patch.object(control.os,'fsync',wraps=control.os.fsync) as sync,mock.patch('builtins.print'):
                runner.execute(args);self.assertEqual(launch.call_count,1)
                self.assertEqual(control.inspect(args.experiment,metadata.bound_control(args.experiment,binding[2]))[0],'CONSUMED')
                with self.assertRaises(ValueError):runner.execute(args)
                args.run=False;runner.execute(args);self.assertEqual(launch.call_count,1)
    def test_metadata_rejects_run_option(self):
        with mock.patch.object(sys,'argv',['metadata','--private-root','a','--source','a','--experiment','a','--run']),contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):metadata.main()
if __name__=='__main__':unittest.main()
