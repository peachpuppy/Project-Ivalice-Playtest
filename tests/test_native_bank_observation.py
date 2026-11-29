"""Authored bank sources and mock managed builds; no game inputs/execution."""
import copy
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import build_private_dev_boot as builder
from dev_boot_build_inputs import prepared_build_inputs, write_mock_runtime_header
from native_bank_observation import observe_bank, OBSERVATION_MIGRATION

BANK='copy_cpu0_2'
SECOND='copy_cpu0_11'
DISPATCH=b'''#include "runtime_arm.h"
#include "copy_cpu0_2.h"
static const uint8_t expected[]={5,6,7,8},literal[]={13,14,15,16};
static const NdsStaticValidationRange dep={0x01000010u,4u,literal};
static const NdsStaticValidation g_validation_copy_cpu0_2_0={0x01000000u,4u,expected,&dep,1u};
const NdsDispatchEntry g_dispatch_copy_cpu0_2[] = {
    {0x01000000u, 0u, copy_cpu0_2_function, &g_validation_copy_cpu0_2_0},
    {0x01000000u, 1u, copy_cpu0_2_function, &g_validation_copy_cpu0_2_0},
};
const unsigned g_dispatch_copy_cpu0_2_len = 2u;
'''
BODY=b'#include "copy_cpu0_2.h"\nunsigned original_calls;\nvoid copy_cpu0_2_function(void){++original_calls;}\n'
HEADER=b'#include "runtime_arm.h"\nextern unsigned original_calls;\nvoid copy_cpu0_2_function(void);\n'

def fixture():
    prepared={'private_main.c':b'/* authored host */\r\n','profile.cmake':
        ('set(dev_cpu0_extra_sources '+ ' '.join('"${CMAKE_CURRENT_LIST_DIR}/'+BANK+suffix+'"' for suffix in ('.c','_dispatch.c','_identity.c'))+')\n').encode(),
        BANK+'.c':BODY,BANK+'_dispatch.c':DISPATCH,BANK+'.h':HEADER,
        BANK+'_identity.c':b'#include "runtime_arm.h"\nunsigned copy_cpu0_2_static(void){return NDS_STATIC_CPU;}\n'}
    return prepared,dict(extra_banks=[dict(id=BANK,cpu=0)])


class ObservationTests(unittest.TestCase):
    def test_exact_rows_validations_and_body_inputs_preserved(self):
        prepared,meta=fixture();before=copy.deepcopy(prepared)
        output,record=observe_bank(prepared,meta,BANK)
        self.assertEqual(prepared,before)
        self.assertEqual(record['wrapped_functions'],1)
        self.assertEqual(record['dispatch_rows'],2)
        self.assertIn(b'static void ivalice_observe_copy_cpu0_2_0(void)',output)
        self.assertEqual(output.count(b'&g_validation_copy_cpu0_2_0},'),2)
        self.assertIn(b'    copy_cpu0_2_function();',output)
        self.assertEqual(output.count(b'DEV_NATIVE_BANK_ENTERED'),1)
        self.assertEqual(observe_bank(prepared,meta,BANK),(output,record))

    def test_version_binds_original_body_dispatch_header_identity(self):
        prepared,meta=fixture();_,original=observe_bank(prepared,meta,BANK)
        for name in original['original_source_sha256']:
            changed=dict(prepared);changed[name]+=b'\n'
            _,new=observe_bank(changed,meta,BANK)
            self.assertNotEqual(new['version_sha256'],original['version_sha256'])
        self.assertEqual(original['original_source_sha256'][BANK+'.c'],hashlib.sha256(BODY).hexdigest())

    def test_rejects_unknown_unlinked_wrong_cpu_and_malformed_rows(self):
        prepared,_=fixture()
        for meta in (None,{},dict(extra_banks=None),dict(extra_banks=[1])):
            with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)
        for changed in ('../escape','copy_cpu2_2','copy_cpu0_99'):
            prepared,meta=fixture()
            with self.assertRaises(ValueError):observe_bank(prepared,meta,changed)
        prepared,meta=fixture();meta['extra_banks'][0]['cpu']=1
        with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)
        prepared,meta=fixture();prepared['profile.cmake']=b''
        with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)
        for replacement in (b'0',b'&unknown_validation'):
            prepared,meta=fixture();prepared[BANK+'_dispatch.c']=DISPATCH.replace(b'&g_validation_copy_cpu0_2_0',replacement)
            with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)
        prepared,meta=fixture();prepared[BANK+'_dispatch.c']=DISPATCH.replace(b'_len = 2u;',b'_len = 3u;')
        with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)

    def test_double_instrumentation_refuses_original_source_confusion(self):
        prepared,meta=fixture();prepared[BANK+'_dispatch.c']=observe_bank(prepared,meta,BANK)[0]
        with self.assertRaises(ValueError):observe_bank(prepared,meta,BANK)

    def build_fixture(self,options=(),*,two_banks=False,error=None):
        temporary=tempfile.TemporaryDirectory(prefix='bank-observation-',dir=os.getenv('IVALICE_AUTHORED_TEST_ROOT'))
        self.addCleanup(temporary.cleanup)
        root=Path(temporary.name)/'DevBoot';root.mkdir();package=root/'startup-20261115-1';package.mkdir()
        prepared,meta=fixture()
        if two_banks:
            for name,data in list(prepared.items()):
                if name.startswith(BANK):
                    prepared[name.replace(BANK,SECOND)]=data.replace(BANK.encode(),SECOND.encode()).replace(
                        b'original_calls',b'second_calls')
            extras=b' '.join(b'"${CMAKE_CURRENT_LIST_DIR}/'+SECOND.encode()+suffix+b'"'
                             for suffix in (b'.c',b'_dispatch.c',b'_identity.c'))
            prepared['profile.cmake']=prepared['profile.cmake'].replace(b')\n',b' '+extras+b')\n')
            meta['extra_banks'].append(dict(id=SECOND,cpu=0))
        base=prepared_build_inputs(private_main=True)
        prepared['profile.cmake']=base['profile.cmake']+prepared['profile.cmake']
        prepared={**base,**prepared}
        write_mock_runtime_header(root/'public tools')
        for name,data in prepared.items():(package/name).write_bytes(data)
        preparation=json.dumps(meta).encode();(package/'preparation.json').write_bytes(preparation)
        cmake=root/'authored cmake';cmake.write_text('never executed')
        mirror=root/'incremental-native-01/source'
        def compile(command,**kwargs):
            self.assertTrue(list(root.glob('.ivalice-active-build-*.lock')))
            if '--build' in command:
                binary=Path(command[command.index('--build')+1])/('Debug/ivalice_dev_boot.exe' if os.name=='nt' else 'ivalice_dev_boot')
                binary.parent.mkdir(parents=True,exist_ok=True);binary.write_bytes(b'authored output, never executed')
            return SimpleNamespace(returncode=0)
        argv=['builder','--package',str(package),'--private-root',str(root),'--source',str(root/'public tools'),'--cmake',str(cmake)]
        argv.extend(options)
        with patch.object(sys,'argv',argv),patch.object(builder, 'mixer_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'video_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'soft3d_identity', return_value={'compiled_sha256':'authored-mock'}), \
             patch.object(builder.subprocess,'run',side_effect=compile) as invoke:
            if error:
                with self.assertRaisesRegex(ValueError,error):builder.main()
                invoke.assert_not_called()
                self.assertFalse((package/'native-build-01').exists())
                self.assertFalse(mirror.parent.exists())
                return
            self.assertEqual(builder.main(),0)
            self.assertEqual(invoke.call_count,2)  # One configure and one build.
        record=json.loads((package/'native-build-01/build.json').read_text())
        for name,data in prepared.items():self.assertEqual((package/name).read_bytes(),data)
        self.assertEqual((package/'preparation.json').read_bytes(),preparation)
        return prepared,meta,mirror,record

    def test_default_managed_build_has_identical_normal_bank_bytes(self):
        prepared,_,mirror,record=self.build_fixture()
        self.assertNotIn('native_bank_observation',record)
        self.assertNotIn('native_bank_observations',record)
        self.assertEqual(record['source_migrations'],{})
        self.assertEqual(record['source_sha256'],record['prepared_source_sha256'])
        self.assertEqual((mirror/(BANK+'_dispatch.c')).read_bytes(),DISPATCH)

    def test_opt_in_records_exact_version_and_truthful_compiled_hash(self):
        prepared,meta,mirror,record=self.build_fixture(['--observe-native-bank',BANK])
        output,expected=observe_bank(prepared,meta,BANK)
        self.assertEqual(record['native_bank_observation'],expected)
        self.assertEqual(record['source_migrations'],{BANK+'_dispatch.c':OBSERVATION_MIGRATION})
        self.assertEqual(record['source_sha256'][BANK+'_dispatch.c'],hashlib.sha256(output).hexdigest())
        self.assertEqual(record['prepared_source_sha256'][BANK+'_dispatch.c'],hashlib.sha256(DISPATCH).hexdigest())
        self.assertEqual((mirror/(BANK+'.c')).read_bytes(),BODY)

    def test_same_cpu_banks_have_independent_dispatch_and_receipts(self):
        for options in (['--observe-native-bank',BANK,SECOND],
                        ['--observe-native-bank',BANK,'--observe-native-bank',SECOND]):
            with self.subTest(options=options):
                prepared,meta,mirror,record=self.build_fixture(options,two_banks=True)
                self.assertNotIn('native_bank_observation',record)
                receipts=record['native_bank_observations']
                self.assertEqual(set(receipts),{BANK,SECOND})
                self.assertNotEqual(receipts[BANK]['version_sha256'],receipts[SECOND]['version_sha256'])
                self.assertEqual(record['source_migrations'],{
                    bank+'_dispatch.c':OBSERVATION_MIGRATION for bank in (BANK,SECOND)})
                for bank in (BANK,SECOND):
                    name=bank+'_dispatch.c'
                    output,expected=observe_bank(prepared,meta,bank)
                    self.assertEqual(receipts[bank],expected)
                    self.assertEqual((mirror/name).read_bytes(),output)
                    marker=('DEV_NATIVE_BANK_ENTERED bank='+bank+' version='+expected['version_sha256']).encode()
                    self.assertEqual(output.count(marker),1)
                    self.assertEqual(record['source_sha256'][name],hashlib.sha256(output).hexdigest())

    def test_repeated_or_unregistered_selection_leaves_no_build_output(self):
        self.build_fixture(['--observe-native-bank',BANK,'--observe-native-bank',BANK],error='duplicate')
        self.build_fixture(['--observe-native-bank',BANK,SECOND],error='uniquely registered')


if __name__=='__main__':unittest.main()
