"""Real metadata entries with dummy game inputs. No native or archived launch."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_exmem_proposal as proposal
import exmem_source_bindings as policy
from test_exmem_proposal import fixture,rebind_authored,write

NAMES={'runtime/ivalice_native_schedule.c','runtime/ivalice_native_schedule.h',
       'runtime/ivalice_native_segment.c','runtime/ivalice_native_segment.h'}

def bound_fixture(root):
    args=fixture(root);folder=root/'source-bindings';folder.mkdir()
    args.source_bindings=folder/'historical-source-bindings-private.json'
    args.source_bindings_sha256=write(args.source_bindings,policy.document())
    for n,(old,_) in policy.PINS.items():
        raw=(proposal.REPO/'tests/fixtures/exmem-source-bindings-v1'/(n+'.txt')).read_bytes()
        assert hashlib.sha256(raw).hexdigest()==old
        p=folder/policy.ARCHIVE_DIRECTORY/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(raw)
    def original(data,m,seal,result):
        for n,(old,_) in policy.PINS.items():
            data['public_sources'][n]=m['public_sources'][n]=old
            seal['checked'][str((proposal.REPO/n).resolve())]=old
    rebind_authored(args,original)
    p=args.preservation/'preservation-private.json';data=json.loads(p.read_bytes())
    data['sources'].update({n:old for n,(old,_) in policy.PINS.items()});write(p,data)
    return args

class SourceBindingsTests(unittest.TestCase):
    def entry(self,args):
        with patch('subprocess.run',side_effect=AssertionError('launch prohibited')),patch('subprocess.check_output',side_effect=AssertionError('launch prohibited')),patch('builtins.print'):
            return proposal.prepare(args)
    def test_literal_public_pins_and_archive_bytes(self):
        self.assertEqual(set(policy.PINS),NAMES)
        self.assertEqual(policy.PUBLISHED_COMMIT,'9b165cf06fdcf632ae46c84fd368cfd197a202c2')
        # Independently fixed versions, not a count or input-derived expectation.
        old=['46e08f7be82314c7c0c6ee74ca7376591b1d9ea230e65d00ebddb8289f38f757',
             '1d61597dd1b682bdd46e9e0ae4f230008a7401b1a9044477b46398d84f0546ba',
             '63592e4d93bc2a02bb3c234325e653e5f9921c84ff5211224ee79da924c266d3',
             '725f23cbebb4c685f821e04fbcc53b67d56757bc089f9adc7bcce5b129f508a8']
        current=['88a5519fcec618fd5e157b91c8c018514821d44f128f595a0a7d5e29e2595d24',
                 '13041593404e9477fd2234253e4e9d448d507d7e7dcc8e6a146ba2cefae83436',
                 'a59d831f8bb9fa6b5b08e581ec9399c5e1acbc737cb48bb98c16f2804856822b',
                 '31caa2173946cf9b111b79608fd53fb69e3da32a6445307db3ba716feb8b4059']
        for n,h,c in zip(sorted(NAMES),old,current):
            self.assertEqual(policy.PINS[n][0],h)
            self.assertEqual(policy.PINS[n][1],c)
            self.assertEqual(hashlib.sha256((proposal.REPO/'tests/fixtures/exmem-source-bindings-v1'/(n+'.txt')).read_bytes()).hexdigest(),h)
            self.assertEqual(hashlib.sha256((proposal.REPO/n).read_bytes()).hexdigest(),policy.PINS[n][1])
    def test_emit_fresh_public_only_binding_input(self):
        with TemporaryDirectory() as d:
            root=Path(d);out=root/'binding-input'
            with patch('subprocess.run',side_effect=AssertionError('launch prohibited')),patch('builtins.print'):
                path=policy.emit(root,out)
            self.assertEqual(json.loads(path.read_bytes()),policy.document())
            before={p:p.read_bytes() for p in out.rglob('*') if p.is_file()}
            with self.assertRaisesRegex(ValueError,'fresh'):policy.emit(root,out)
            self.assertEqual(before,{p:p.read_bytes() for p in out.rglob('*') if p.is_file()})
            with self.assertRaisesRegex(ValueError,'repository'):
                policy.emit(proposal.REPO.parent,proposal.REPO/'build'/'forbidden-source-bindings')
    def test_real_entry_four_bindings_and_same_48_effects(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=bound_fixture(root);result=self.entry(args)
            resolved=result['historical_evidence']['explicit_source_resolution']
            self.assertEqual(set(resolved['mappings']),NAMES);self.assertFalse(resolved['current_sources_are_old_execution_identity'])
            self.assertEqual(result['case_count'],48)
            self.assertEqual({(r['case'],r['first'],r['quantum'],r['exmem_fixture']) for r in result['schedules']},
                {(c,f,q,x) for c in (0,1) for f in (0,1) for q in (1,2,4) for x in ('A','B','C','D')})
            for n,(old,current) in policy.PINS.items():
                value=resolved['mappings'][n];self.assertEqual((value['sha256'],value['current_sha256']),(old,current))
                self.assertFalse(value['archived_code_executed'])
                self.assertEqual(hashlib.sha256((args.out/policy.ARCHIVE_DIRECTORY/n).read_bytes()).hexdigest(),old)
            raw=(args.out/'exmem-proposal-private.json').read_bytes()
            with patch('subprocess.run',side_effect=AssertionError('launch prohibited')),patch('builtins.print'):
                proposal.verify(args,args.out/'exmem-proposal-private.json',hashlib.sha256(raw).hexdigest())
            # Same semantic predictions as the old/default authored entry.
            other=fixture(root/'baseline');baseline=self.entry(other)
            self.assertEqual(result['schedules'],baseline['schedules'])
    def test_real_entry_document_controls(self):
        controls=('missing','extra','old_hash','current_hash','archive','schema','profile','commit','review','directory','hash')
        for kind in controls:
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                args=bound_fixture(Path(d));value=policy.document();n=sorted(NAMES)[0]
                if kind=='missing':value['mappings'].pop(n)
                if kind=='extra':value['mappings']['runtime/unexpected.c']=deepcopy(value['mappings'][n])
                if kind=='old_hash':value['mappings'][n]['old_sha256']='0'*64
                if kind=='current_hash':value['mappings'][n]['current_sha256']='0'*64
                if kind=='archive':value['mappings'][n]['archive']='../unrelated.c'
                if kind=='schema':value['schema']=True
                if kind=='profile':value['profile']='unreviewed'
                if kind=='commit':value['published_commit']='0'*40
                if kind=='review':value['current_review']='unreviewed'
                if kind=='directory':value['archive_directory']='../other'
                args.source_bindings_sha256=write(args.source_bindings,value)
                if kind=='hash':args.source_bindings_sha256='0'*64
                with self.assertRaisesRegex(ValueError,'binding|identity'):self.entry(args)
                self.assertFalse(args.out.exists())
    def test_real_entry_archive_identity_and_original_seal_controls(self):
        for kind in ('missing_archive','wrong_archive','extra_archive','old_seal','no_optin','no_hash'):
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                args=bound_fixture(Path(d));n=sorted(NAMES)[0];archive=args.source_bindings.parent/policy.ARCHIVE_DIRECTORY/n
                if kind=='missing_archive':archive.unlink()
                if kind=='wrong_archive':archive.write_bytes(b'authored corrupt historical source')
                if kind=='extra_archive':archive.with_name('unexpected.txt').write_text('authored extra')
                if kind=='old_seal':
                    def mutate(data,m,seal,result):
                        data['public_sources'][n]=m['public_sources'][n]='1'*64
                        seal['checked'][str((proposal.REPO/n).resolve())]='1'*64
                    rebind_authored(args,mutate)
                    p=args.preservation/'preservation-private.json';v=json.loads(p.read_bytes());v['sources'][n]='1'*64;write(p,v)
                if kind=='no_optin':args.source_bindings=args.source_bindings_sha256=None
                if kind=='no_hash':args.source_bindings_sha256=None
                with self.assertRaisesRegex(ValueError,'binding|identity|historical|archive'):self.entry(args)
                self.assertFalse(args.out.exists())
    def test_simulated_links_reject_before_read(self):
        # Portable filesystem-resolution simulation: validators remain active;
        # no symlink privilege, external files or interpreter are needed.
        for kind in ('in_scope','outside','late_link'):
            with self.subTest(kind=kind),TemporaryDirectory() as d:
                root=Path(d);args=bound_fixture(root);n=sorted(NAMES)[0]
                archive=args.source_bindings.parent/policy.ARCHIVE_DIRECTORY/n
                target=root/'linked.txt' if kind!='outside' else root.parent/'unrelated.txt'
                real_resolve=Path.resolve;real_read=proposal.Reads.read;consumed=False
                def resolve(path,*a,**kw):
                    if path==archive and (kind!='late_link' or consumed):return target
                    return real_resolve(path,*a,**kw)
                def read(reader,path,*a,**kw):
                    nonlocal consumed
                    self.assertNotEqual(Path(path),target,'linked target must never be read')
                    raw=real_read(reader,path,*a,**kw)
                    if Path(path)==archive:consumed=True
                    return raw
                with patch.object(Path,'resolve',resolve),patch.object(proposal.Reads,'read',read):
                    with self.assertRaisesRegex(ValueError,'link'):self.entry(args)
    def test_scope_and_replacement_reject(self):
        with TemporaryDirectory() as d:
            root=Path(d);args=bound_fixture(root);args.source_bindings=proposal.REPO/'AGENTS.md'
            with self.assertRaisesRegex(ValueError,'repository'):self.entry(args)
            args=bound_fixture(root/'replacement');n=sorted(NAMES)[0]
            archive=args.source_bindings.parent/policy.ARCHIVE_DIRECTORY/n
            real=proposal.Reads.read;changed=False
            def replace(reader,path,*a,**kw):
                nonlocal changed
                raw=real(reader,path,*a,**kw)
                if Path(path)==archive and not changed:archive.write_bytes(b'authored replacement');changed=True
                return raw
            with patch.object(proposal.Reads,'read',replace),self.assertRaisesRegex(ValueError,'identity|changed'):self.entry(args)

if __name__=='__main__':unittest.main()
