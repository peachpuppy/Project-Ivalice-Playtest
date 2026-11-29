"""Authored dataflow maps and rooted native preparation; no private game inputs."""
import copy
import hashlib
import json
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_cpu1_mapped_links as mapped
import test_private_cpu1_links as copied
import test_private_resident_region as fixtures
from test_arm7_arm_coverage import body,slot


LOAD=0x03800000
RUNTIME=0x037f8000


def certificate(runtime=RUNTIME):
    image=bytearray(128);struct.pack_into('<2I',image,0,0xe4903004,0xe4813004)
    words=[0xea000002,0xe16f0f10,0xef000000,0xfa000000,
           0xe92d4010,0xe3a04001,0xe59f0004,0xe12fff1e,
           0xe3a0a001,0x12345678,0xe3a0b001,0xe12fff1e]+[0]*4
    struct.pack_into('<16I',image,32,*words);events=[]
    for i,word in enumerate(words):
        events.extend([dict(kind='instruction',pc=LOAD,raw=0xe4903004,flags=0xdf),
                       dict(kind='read',address=LOAD+32+i*4,width=4,value=word),
                       dict(kind='instruction',pc=LOAD+4,raw=0xe4813004,flags=0xdf),
                       dict(kind='write',address=runtime+i*4,width=4,value=word)])
    record=dict(source_image_sha256=hashlib.sha256(image).hexdigest(),no_native_execution=True,
                unknown_output_values_supplied=False,second_blocker='unknown tail target',second_audit=events,
                copy=dict(physical_destination=runtime+80,size=4,native_admission=False),
                additional_copy=dict(physical_destination=runtime+88,size=4,native_admission=False))
    return bytes(image),record


class MappedLinks(unittest.TestCase):
    def test_exact_origins_and_control_bytes_are_reconstructed(self):
        image,record=certificate();mapping,spans,report=mapped.verify_record(record,image,LOAD)
        self.assertEqual(report['mapped_bytes'],64);self.assertEqual(report['audited_instructions'],32)
        self.assertEqual(spans,[dict(start=RUNTIME,end=RUNTIME+64,source=LOAD+32)])
        self.assertEqual(mapping[RUNTIME+19]['source'],LOAD+51)
        changed=bytearray(image);changed[0]^=1
        with self.assertRaisesRegex(ValueError,'source-bound conditional'):mapped.verify_record(record,changed,LOAD)
        record['source_image_sha256']=hashlib.sha256(changed).hexdigest()
        with self.assertRaisesRegex(ValueError,'control differs'):mapped.verify_record(record,changed,LOAD)

    def test_clobbered_source_store_and_opaque_ranges_never_become_origin_bytes(self):
        image,record=certificate();record['second_audit'][-1]['value']^=1
        # A value disagreement prevents the last word receiving source provenance.
        mapping,_,_=mapped.verify_record(record,image,LOAD)
        self.assertNotIn(RUNTIME+60,mapping)
        image,record=certificate();record['copy']['physical_destination']=RUNTIME+16
        mapping,spans,_=mapped.verify_record(record,image,LOAD)
        self.assertFalse(any(RUNTIME+16+i in mapping for i in range(4)))
        chosen,stats=mapped.walk({RUNTIME+16},set(),spans,image,LOAD,False)
        self.assertFalse(chosen);self.assertEqual(stats['deferred'],{'outside_whole_proven_compiler_slice':1})

    def test_rooted_path_skips_unconditional_branch_data_and_stops_at_return(self):
        image,record=certificate();_,spans,_=mapped.verify_record(record,image,LOAD)
        chosen,stats=mapped.walk({RUNTIME},set(),spans,image,LOAD,False)
        self.assertEqual(set(chosen),{RUNTIME,RUNTIME+16,RUNTIME+20,RUNTIME+24,RUNTIME+28})
        self.assertNotIn(RUNTIME+32,chosen)
        self.assertEqual(stats['instruction_kinds']['save_block'],1)
        self.assertEqual(chosen[RUNTIME+16]['evidence'],dict(kind='decoded_direct_edge',origin=RUNTIME))
        chosen,_=mapped.walk({RUNTIME},set(),spans,image,LOAD,False,2)
        self.assertEqual(set(chosen),{RUNTIME,RUNTIME+16})
        self.assertFalse(mapped.walk(set(),set(),spans,image,LOAD,False)[0])
        for maximum in (0,4097,True):
            with self.assertRaises(ValueError):mapped.walk({RUNTIME},set(),spans,image,LOAD,False,maximum)

    def test_condition_failed_path_is_kept_and_calls_do_not_invent_indirect_targets(self):
        image=bytearray(64);struct.pack_into('<4I',image,0,0x112fff12,0xeb000001,0xe12fff1e,0xe16f0f10)
        struct.pack_into('<I',image,16,0xe12fff1e)
        spans=[dict(start=RUNTIME,end=RUNTIME+64,source=LOAD)]
        chosen,_=mapped.walk({RUNTIME},set(),spans,image,LOAD,False)
        self.assertEqual(set(chosen),{RUNTIME,RUNTIME+4,RUNTIME+8,RUNTIME+16})

    def test_writeback_offset_alias_rejects_the_root_but_nonwriteback_may_proceed(self):
        spans=[dict(start=RUNTIME,end=RUNTIME+16,source=LOAD)]
        for invalid,valid in ((0xe7b10001,0xe7910001),(0xe1b100b1,0xe19100b1)):
            image=struct.pack('<4I',invalid,0xe3a04001,0xe12fff1e,0)
            self.assertFalse(mapped.walk({RUNTIME},set(),spans,image,LOAD,False)[0])
            image=struct.pack('<4I',valid,0xe3a04001,0xe12fff1e,0)
            self.assertEqual(set(mapped.walk({RUNTIME},set(),spans,image,LOAD,False)[0]),{RUNTIME,RUNTIME+4,RUNTIME+8})

    def test_later_partial_overwrite_and_disjoint_spans_cannot_pad_a_compiler_image(self):
        image,record=certificate();record['second_audit'].append(dict(kind='write',address=RUNTIME+18,width=2,value=0))
        _,spans,_=mapped.verify_record(record,image,LOAD)
        self.assertIsNone(mapped.compiler_slice(RUNTIME+16,spans,[s['start'] for s in spans],False,image,LOAD))
        isolated=[dict(start=RUNTIME,end=RUNTIME+4,source=LOAD)]
        self.assertIsNone(mapped.compiler_slice(RUNTIME,isolated,[RUNTIME],False,image,LOAD))
        self.assertIsNone(mapped.compiler_slice(RUNTIME+2,spans,[s['start'] for s in spans],False,image,LOAD))

    def test_main_ram_alias_requires_the_enabled_mirror_and_checks_exact_source(self):
        physical=0x02001000;alias=physical+0x400000;image,record=certificate(physical)
        mapping,_,_=mapped.verify_record(record,image,LOAD)
        bank=dict(runtime_start=alias,source_start=LOAD+32)
        copies=[(bank,image[32:40],set())]
        self.assertEqual(mapped.bind_copies(copies,mapping,image,LOAD,True),8)
        with self.assertRaisesRegex(ValueError,'certified byte origins'):mapped.bind_copies(copies,mapping,image,LOAD,False)
        bank['source_start']+=4
        with self.assertRaisesRegex(ValueError,'certified byte origins'):mapped.bind_copies(copies,mapping,image,LOAD,True)

    def test_compiler_windows_keep_sixteen_kib_bound_and_distinct_source_spans(self):
        image=bytes(40000);spans=[dict(start=RUNTIME,end=RUNTIME+32784,source=LOAD),
                                 dict(start=RUNTIME+32784,end=RUNTIME+32800,source=LOAD+35000)]
        starts=[s['start'] for s in spans]
        for offset,size in ((0,16384),(16384,16384),(32768,16),(32784,16)):
            window=mapped.compiler_slice(RUNTIME+offset,spans,starts,False,image,LOAD)
            self.assertEqual(window[0],RUNTIME+offset);self.assertEqual(len(window[2]),size)
        self.assertEqual(mapped.compiler_slice(RUNTIME+32784,spans,starts,False,image,LOAD)[1],LOAD+35000)

    def set_package(self):
        fixture=copied.CPU1Tests('test_window_identity_mode_and_original_bytes');fixture.setUp()
        self.addCleanup(fixture.doCleanups);f=fixture.f;image,record=certificate();name=fixture.name
        (f.pkg/'image1.bin').write_bytes(image);f.make_config('authored_cpu1','cpu1.toml',1,LOAD,image,{(LOAD,'arm')})
        f.make_config(name,name+'.toml',1,RUNTIME,image[32:40],{(RUNTIME,'arm')})
        (f.pkg/(name+'.bin')).write_bytes(image[32:40]);(f.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,{(RUNTIME,'arm')}))
        (f.pkg/(name+'.c')).write_text(body(RUNTIME,{RUNTIME:slot(RUNTIME,RUNTIME+16,'b')}))
        f.meta['extra_banks'][-1].update(runtime_start=RUNTIME,source_start=LOAD+32,size=8,entry_count=1);f.save_meta()
        (f.pkg/'private_main.c').write_text((f.pkg/'private_main.c').read_text()+'\np.main_ram_mirrors=1;p.ds_wram=1;')
        proof=f.root/'authored-proof.json';proof.write_text(json.dumps(record));args=fixture.args;args.provenance=proof
        return f,args,record

    def test_generation_keeps_parent_exact_and_registers_only_rooted_arm_rows(self):
        f,args,record=self.set_package();before={p.name:p.read_bytes() for p in f.pkg.iterdir() if p.is_file()}
        def emit(command,**kwargs):
            out=Path(command[command.index('--out')+1]);name=command[command.index('--bank')+1]
            config=(out/(name+'.toml')).read_text();self.assertIn('cpu="arm7"',config)
            keys={(int(a),m) for a,m,w in mapped.cpu1.links.region.ENTRY.findall(config) if w=='4'}
            self.assertEqual({a for a,_ in keys},{RUNTIME+i for i in (16,20,24,28)})
            (out/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,keys))
            (out/(name+'.c')).write_text(''.join(body(a,{a:slot(a+4,a+4,'f')}) for a,_ in keys))
            (out/(name+'.h')).write_text('/* authored */')
        with patch.object(mapped.cpu1.subprocess,'run',side_effect=emit):result=mapped.prepare(args)
        self.assertEqual(result['added_dispatch_entries'],4);self.assertEqual(result['remaining_positive_entries'],0)
        self.assertEqual(result['resolved_input_targets'],1);self.assertEqual(result['new_missing_emitted_targets'],0)
        meta=json.loads((args.out/'preparation.json').read_text());bank=meta['extra_banks'][-1]
        self.assertEqual(bank['source_kind'],'loader_image_copy');self.assertEqual(bank['source_start'],LOAD+32)
        self.assertEqual(bank['size'],64)
        for name,data in before.items():self.assertEqual((f.pkg/name).read_bytes(),data)

    def test_wrong_proof_fails_before_creating_output_and_plan_does_not_write(self):
        f,args,record=self.set_package();args.plan_only=True
        report=mapped.prepare(args);self.assertEqual(report['walk']['selected_entries'],4);self.assertFalse(args.out.exists())
        record['unknown_output_values_supplied']=True;args.provenance.write_text(json.dumps(record))
        with self.assertRaisesRegex(ValueError,'conditional copy record'):mapped.prepare(args)
        self.assertFalse(args.out.exists())

    def test_resident_key_does_not_hide_distinct_copied_source_at_same_runtime_pc(self):
        f,args,_=self.set_package();image,record=certificate(LOAD+16)
        original=bytearray(192);original[:8]=image[:8];original[64:128]=image[32:96]
        for event in record['second_audit']:
            if event['kind']=='read':event['address']+=32
        record['source_image_sha256']=hashlib.sha256(original).hexdigest()
        record['copy']['physical_destination']=LOAD+512;record['additional_copy']['physical_destination']=LOAD+520
        keys={(LOAD,'arm'),(LOAD+32,'arm')}
        f.meta['images'][1]['bytes']=len(original)
        (f.pkg/'image1.bin').write_bytes(original);f.make_config('authored_cpu1','cpu1.toml',1,LOAD,original,keys)
        (f.pkg/'authored_cpu1_dispatch.c').write_text(fixtures.dispatch('authored_cpu1',keys))
        name=f.meta['extra_banks'][-1]['id'];runtime=LOAD+16
        f.make_config(name,name+'.toml',1,runtime,original[64:72],{(runtime,'arm')})
        (f.pkg/(name+'.bin')).write_bytes(original[64:72]);(f.pkg/(name+'_dispatch.c')).write_text(fixtures.dispatch(name,{(runtime,'arm')}))
        (f.pkg/(name+'.c')).write_text(body(runtime,{runtime:slot(runtime,runtime+16,'b')}))
        f.meta['extra_banks'][-1].update(runtime_start=runtime,source_start=LOAD+64)
        report,rows=mapped.plan(f.pkg,f.meta,record)
        self.assertIn(LOAD+32,{row['address'] for row in report['selected']})
        self.assertEqual(report['walk']['selected_entries'],4)


if __name__=='__main__':unittest.main()
