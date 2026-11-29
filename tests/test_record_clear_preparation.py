"""Authored metadata/files only. Never reads private game data or launches banks."""
from copy import deepcopy
from pathlib import Path
import io
import json
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from record_clear_profile import strict_json,exact_ids,same,value_rule,fact_metadata,parse_old_sites
import prepare_native_record_clear as prep


class PreparationChecks(unittest.TestCase):
    def test_strict_keys_numbers_and_identity_types(self):
        for text in ('{"x":1,"x":2}','{"x":NaN}','{"x":Infinity}'):
            with self.assertRaises(ValueError):strict_json(text)
        self.assertFalse(same({'x':0},{'x':False}))
        self.assertFalse(same({'x':[1]},{'x':[1.0]}))
        ids={'authored':'a'*64};exact_ids(ids,deepcopy(ids))
        for changed in ({},{'extra':'a'*64},{'authored':'b'*64},{'authored':True}):
            with self.assertRaises(ValueError):exact_ids(ids,changed)

    def test_closed_form_source_terms_not_evaluated(self):
        definitions={'selector_before_save':'0','link_before_save':'1234','alias':'H.cpu0.r[7]'}
        self.assertEqual(value_rule('selector_before_save',definitions,1),[1,0,0])
        self.assertEqual(value_rule('link_before_save',definitions,1),[1,0,1234])
        self.assertEqual(value_rule('alias',definitions,1),[0,7,0])
        self.assertEqual(value_rule('H.cpu0.r[13] - 24',definitions,1),[2,13,24])
        self.assertEqual(value_rule('read16(H.memory, recorded_shared_field)',definitions,1),[0,1,0])
        for text in ('H.cpu0.r[16]','H.cpu0.r[13] - 25','read16(other)',"__import__('os').system('bad')",'1+2','-1','4294967296'):
            with self.assertRaises(ValueError):value_rule(text,definitions,1)
        with self.assertRaises(ValueError):value_rule('a',{'a':'b','b':'a'},1)

    def test_existing_fact_projection_and_malformed_markers(self):
        row={'op':'mov','cond':14,'flags':0,'immediate':False,'stype':0,'sreg':False,'samount':0,'srm':3,'rd':4}
        self.assertEqual(fact_metadata(row),{'reads':8,'writes':16,'flags':0,'kind':'DATA','registers':0,'thumb':0})
        before=deepcopy(row);fact_metadata(row);self.assertEqual(row,before)
        for condition in (0,1):
            conditional=deepcopy(row);conditional['cond']=condition
            self.assertEqual(fact_metadata(conditional)['flags'],0x40000000)
        for key,value in [('flags',False),('flags',None),('cond',True),('op',None),('stype',1),('rd',15)]:
            bad=deepcopy(row);bad[key]=value
            with self.assertRaises(ValueError):fact_metadata(bad)
        save={'op':'stm','cond':14,'brn':13,'bl_wb':True,'bl_pre':True,'bl_add':False,'bl_load':False,'regs':0x40f4}
        self.assertEqual(fact_metadata(save)['kind'],'SAVE_BLOCK')
        save['regs']=True
        with self.assertRaises(ValueError):fact_metadata(save)

    def test_resolved_path_guards_root_ancestor_and_escape(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);public=root/'public';public.mkdir()
            self.assertEqual(prep.private_path(root,root/'private-output',public),(root/'private-output').resolve())
            for path in (public/'bank.bin',root,root/'x/../../escape'):
                with self.assertRaises(ValueError):prep.private_path(root,path,public)

    def fixture(self,directory):
        source={'python':{'schema':1,'roots':['authored.py'],'sources':{'authored.py':'a'*64}},'support':{'authored.c':'b'*64}}
        root=Path(directory);banks=root/'banks';banks.mkdir();required={}
        for name in ('native_delay_cases.c','native_protocol_cases.c','native_post_sync_cases.c','native_exmem_cases.c','bootstrap_namespace.h','native_record_clear_cases.c'):
            (root/name).write_text('authored\n');required[name]=prep.sha((root/name).read_bytes())
        bank_files={}
        for suffix in ('.c','_dispatch.c','_identity.c','.bin','.toml'):
            name='authored'+suffix;(banks/name).write_bytes(b'authored');bank_files[name]=prep.sha(b'authored');required['banks/'+name]=bank_files[name]
        record={k:None for k in prep.MANIFEST_FIELDS}
        record.update({'schema':1,'profile':'native-record-clear-prepared-v1','scope':deepcopy(prep.SCOPE),'run_gate':'disabled','original_execution':False,'live_gate':'UNSATISFIED','source_snapshot':source,'source_hashes':{**source['python']['sources'],**source['support']},'required_files':required,'bank_files':bank_files,'bank_specs':[{'name':'authored','cpu':0}],'direct_keyset_complete':True,'base_sha256':prep.BASE_SHA,'source_review_sha256':prep.REVIEW_SHA})
        bootstrap=root/'predecessor-bootstrap';bootstrap.mkdir()
        legacy=root/'predecessor-cases.c';legacy.write_text('authored legacy')
        for name in ('native_arm9_init.c','native_arm9_init_dispatch.c'):
            (bootstrap/name).write_text('authored predecessor')
        ids={str(p.resolve()):prep.sha(p.read_bytes()) for p in (bootstrap/'native_arm9_init.c',bootstrap/'native_arm9_init_dispatch.c',legacy)}
        predecessor={'bootstrap':str(bootstrap),'legacy_cases':str(legacy)}
        authority=prep.manifest_authority(root.parent,root,predecessor,{'groups':{'authored':{'cpu':0}}},ids)
        record.update({k:deepcopy(authority[k]) for k in ('banks','bootstrap','legacy_cases','bank_specs')})
        (root/'preparation-private.json').write_text('{}')
        record.update(inputs=ids,preparation_sha256=prep.sha((root/'preparation-private.json').read_bytes()))
        return record,source,authority

    def test_real_metadata_entry_never_launches_and_rejects_corruptions(self):
        with tempfile.TemporaryDirectory() as directory:
            record,source,authority=self.fixture(directory);before=deepcopy(record)
            with patch.object(prep.subprocess,'Popen',side_effect=AssertionError('metadata must not launch')):
                result=prep.metadata_verify(directory,record,source,authority)
                self.assertFalse(result['original_execution']);self.assertEqual(result['live_gate'],'UNSATISFIED')
                controls=[]
                for key,value in [('run_gate','enabled'),('original_execution',0),('live_gate','PASSED'),('schema',True),('source_hashes',{}),('base_sha256','f'*64),('direct_keyset_complete',1)]:
                    bad=deepcopy(record);bad[key]=value;controls.append(bad)
                bad=deepcopy(record);bad['scope']['schedules']=True;controls.append(bad)
                bad=deepcopy(record);bad['public_sources']={};controls.append(bad)
                bad=deepcopy(record);del bad['required_files']['native_record_clear_cases.c'];controls.append(bad)
                bad=deepcopy(record);bad['source_snapshot']['python']['schema']=True;controls.append(bad)
                bad=deepcopy(record);bad['required_files']['../escape']='a'*64;controls.append(bad)
                for bad in controls:
                    saved=deepcopy(bad)
                    with self.assertRaises(ValueError):prep.metadata_verify(directory,bad,source,authority)
                    self.assertEqual(saved,bad)
                path=Path(directory)/'banks/extra.c';path.write_text('not approved')
                with self.assertRaises(ValueError):prep.metadata_verify(directory,record,source,authority)
            self.assertEqual(record,before)

    def test_required_file_hash_and_catalog_parser(self):
        with tempfile.TemporaryDirectory() as directory:
            record,source,authority=self.fixture(directory)
            (Path(directory)/'native_record_clear_cases.c').write_text('changed')
            with self.assertRaises(ValueError):prep.metadata_verify(directory,record,source,authority)
        text='static const IvnArmSite delay_cpu0_sites[]={{16u,123u,0u,0u,0u,IVNA_DATA,0u,authored,0u}};\nstatic const IvnArmSite delay_cpu1_sites[]={{32u,3u,0u,0u,0u,IVNA_SERVICE,0u,NULL,1u}};'
        parsed=parse_old_sites(text);self.assertEqual(parsed[0][16]['word'],123);self.assertEqual(parsed[1][32]['thumb'],1)
        self.assertEqual(parse_old_sites(text.replace('0u','0').replace('1u','1')),parsed)
        with self.assertRaises(ValueError):parse_old_sites(text.replace('123u','bad'))

    def test_manifest_redirects_rejected_at_real_build_and_verify_entry(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);record,source,authority=self.fixture(root)
            args=SimpleNamespace(cmake=Path('/installed/cmake.exe'))
            data={'inputs':deepcopy(record['inputs'])}
            manifest=root/'native-record-clear-experiment-private.json'
            controls=[]
            for key in ('banks','bootstrap','legacy_cases'):
                bad=deepcopy(record);bad[key]=str(root/('redirect-'+key));controls.append(bad)
            # Every consumed bank identity/keyset must match derived authority,
            # including strict bool-vs-int CPU typing and duplicate/extra fields.
            for specs in ([],[{'name':'authored','cpu':1}],[{'name':'other','cpu':0}],
                          record['bank_specs']+[{'name':'extra','cpu':1}],
                          record['bank_specs']*2,[{'name':'authored','cpu':False}],
                          [{'name':'authored','cpu':0,'extra':1}],
                          [{'name':'authored'}],[{'cpu':0}]):
                bad=deepcopy(record);bad['bank_specs']=deepcopy(specs);controls.append(bad)
            for key in ('banks','bootstrap','legacy_cases','bank_specs'):
                bad=deepcopy(record);del bad[key];controls.append(bad)
            for bad in controls:
                reads=prep.Reads(root.parent,root/'upstream')
                manifest.write_text(json.dumps(bad));saved=deepcopy(bad)
                before={str(p):p.read_bytes() for p in root.rglob('*') if p.is_file()}
                # Only the upstream/pinned-loader boundary is authored here;
                # real build/verify, captured manifest read/hash/parse, bindings
                # and pre-tool checks execute. No tool/subprocess may start.
                with patch.object(prep,'loaded',return_value=(reads,root,data,authority)), \
                     patch.object(prep,'SNAPSHOT',source),patch.object(prep,'stable'), \
                     patch.object(prep,'tool',side_effect=AssertionError('tool launch forbidden')) as launch, \
                     patch.object(prep.subprocess,'Popen',side_effect=AssertionError('subprocess forbidden')):
                    for entry in (prep.build,prep.verify):
                        with self.assertRaisesRegex(ValueError,'((manifest path|bank specs) differ|exact manifest fields)'):
                            entry(args)
                    launch.assert_not_called()
                self.assertEqual(saved,bad)
                self.assertEqual(before,{str(p):p.read_bytes() for p in root.rglob('*') if p.is_file()})
            # Positive actual verify entry works with independent authority and
            # unchanged compiled predecessor bytes; never launches a process.
            manifest.write_text(json.dumps(record))
            reads=prep.Reads(root.parent,root/'upstream')
            with patch.object(prep,'loaded',return_value=(reads,root,data,authority)), \
                 patch.object(prep,'SNAPSHOT',source),patch.object(prep,'stable'), \
                 patch.object(prep.subprocess,'Popen',side_effect=AssertionError('forbidden')), \
                 patch('sys.stdout',new_callable=io.StringIO):
                prep.verify(args)
            missing=deepcopy(record['inputs']);missing.pop(str(Path(authority['legacy_cases']).resolve()))
            with self.assertRaisesRegex(ValueError,'outside pinned authority'):
                prep.manifest_authority(root.parent,root,authority,{'groups':{'authored':{'cpu':0}}},missing)
            # A hash-pinned compiled predecessor change must also reject.
            Path(authority['legacy_cases']).write_text('changed authored predecessor')
            with self.assertRaisesRegex(ValueError,'predecessor bytes differ'):
                prep.metadata_verify(root,record,source,authority)

    def test_tool_modes_cannot_select_original_executable(self):
        with patch.object(prep.subprocess,'Popen',side_effect=AssertionError('forbidden launch')):
            for stage,command in [('run',['native_record_clear_test.exe']),('cmake',['native_record_clear_test.exe','--build','x']),('cmake',['cmake.exe','--run','x'])]:
                with self.assertRaises(ValueError):prep.tool({},stage,command,'unused',1)
            with patch.object(sys,'argv',['prepare','--stage','run','--private-root','unused','--source','unused','--out','unused']),patch('sys.stderr',new_callable=io.StringIO):
                with self.assertRaises(SystemExit):prep.main()


if __name__=='__main__':unittest.main()
