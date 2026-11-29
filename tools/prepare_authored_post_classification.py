"""Generate only authored record-update/restoration bytes with the pinned tool."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

import prepare_authored_cpu_banks as banks
from post_classification_profile import authored, instruction_section
from reference_source_guard import capture
from rendered_source import rendered_sha256

ROOT=Path(__file__).resolve().parents[1]
HEADER_CANONICAL_LF='1e5f48ad22c287bd5b2aa9ba58ce3061400891caed2e5ef5a6f07d7a91e98032'
ACCOUNTING_PATH='tests/fixtures/post-classification-v2/accounting.json'
ACCOUNTING_SHA='35df68170fa3c16ed3a6f1d39e303710ff233666eca08bf648fcb0ed5e96f5ae'
ORACLE_SHA='eaa0de0a64e6504c80182623ed5e6c40cd385c2c8d9939a5ed1b6aea775063d9'
ROUTE_POLICY_SHA='f76bdc73d39d77bbd5e4521429e0f96dc783fe069789c6d5e159b2a86bbb29b4'


def checked_route_policy(raw=None):
    # Semantic compatibility pin only: normalize checkout line endings. Actual
    # compiler source bytes remain independently RAW-bound by build_checks.
    if raw is None:raw=(ROOT/'runtime/ivalice_native_arm_bridge.c').read_bytes()
    if type(raw) is not bytes or hashlib.sha256(raw.replace(b'\r\n',b'\n')).hexdigest()!=ROUTE_POLICY_SHA:
        raise ValueError('checked write-route policy changed; fresh focused review required')


def fixture():
    record,producer,profile=authored();image=bytearray(0x5004)
    for row in record['facts']:struct.pack_into('<I',image,row['pc']-0x1000,row['word'])
    struct.pack_into('<HH',image,0x5000,0xdf03,0x4770)
    entries=[('instruction_%08x'%pc,pc,'arm',4) for pc in producer['pc']+profile['pc']]
    entries.append(('unused_delay',0x6000,'thumb',4))
    return image,entries


def generate_fixture(source,out):
    checked_route_policy()
    header=(source/'recompiler/armv4t/runtime_arm.h').read_bytes()
    if hashlib.sha256(header.replace(b'\r\n',b'\n')).hexdigest()!=HEADER_CANONICAL_LF:
        raise ValueError('authored checked runtime header differs')
    before=capture(ROOT,('tools/prepare_authored_post_classification.py',))
    banks.BASE=0x1000
    banks.prepare(source,out,fixture(),Path(__file__))
    _,producer,profile=authored()
    for cpu in (0,1):
        body=(out/('authored_cpu%d.c'%cpu)).read_bytes().decode('utf-8')
        pcs=[int(pc,16) for pc in re.findall(r'/\* ([0-9a-fA-F]{8})\s+[0-9a-fA-F]{8} [AT] ',body)]
        expected=set(producer['pc']+profile['pc']+[0x6000,0x6002])
        if len(pcs)!=25 or set(pcs)!=expected or set(profile['stop'])&set(pcs):
            raise ValueError('exact23 ARM sites/two unexecuted Thumb sites;neither stop generated')
        for pc in producer['pc']+profile['pc']:instruction_section(body,pc)
    if capture(ROOT,('tools/prepare_authored_post_classification.py',))!=before:
        raise ValueError('authored generation sources changed')
    return before


def accounting():
    checked_route_policy()
    if hashlib.sha256((ROOT/'tests/fixtures/post-classification-v1/oracle.inc').read_bytes()).hexdigest()!=ORACLE_SHA:
        raise ValueError('independent literal C oracle changed')
    raw=(ROOT/ACCOUNTING_PATH).read_bytes()
    if hashlib.sha256(raw).hexdigest()!=ACCOUNTING_SHA:raise ValueError('independent authored model changed')
    return json.loads(raw)


def check_emission(text,cpu=0):
    model=accounting()
    for pc,h in model['complete_emitted_sections_sha256'][str(cpu)].items():
        if rendered_sha256(instruction_section(text,int(pc)))!=h:
            raise ValueError('complete authored semantic/hook/timing section differs')


def main(source,out):
    before=generate_fixture(source,out);model=accounting();rejects=0;rendered_rejects=0
    route=(ROOT/'runtime/ivalice_native_arm_bridge.c').read_bytes();route_rejects=0
    checked_route_policy(route.replace(b'\r\n',b'\n').replace(b'\n',b'\r\n'))
    for old,new in ((b'if(io(a))',b'if(1)'),(b'0x04000180',b'0x08000180'),(b'write_bus(uint32_t a',b'write_bus(uint32_t b')):
        changed=route.replace(old,new,1)
        if changed==route:raise ValueError('missing checked-route mutation anchor')
        try:checked_route_policy(changed)
        except ValueError:route_rejects+=1
        else:raise ValueError('changed checked write policy accepted')
    for cpu in (0,1):
        text=(out/('authored_cpu%d.c'%cpu)).read_bytes().decode('utf-8');check_emission(text,cpu)
        for old,new in [
            ('arm_set_nzcv_sub(_rn_00001008, 0x00000000u, _r_00001008);','arm_set_nz(_r_00001008);'),
            ('bus_write_u16(_ea_00001014 & ~1u','bus_write_u8(_ea_00001014 & ~1u'),
            ('_rm_0000101C = g_cpu.R[10]','_rm_0000101C = g_cpu.R[11]'),
            ('arm_cond_passes_i(0x0u)','arm_cond_passes_i(0x1u)'),
            ('arm9_refill_cycles(0x00001100u)','2u'),
            ('arm9_cycle_combine(_code_00001014, _data_00001014, _int_00001014, 1u)','2u'),
            ('~0x000000FFu','~0x000000BFu'),
            ('_bxt_00001114 = g_cpu.R[14]','_bxt_00001114 = g_cpu.R[13]'),
            ('g_cpu.R[2] = g_cpu.cpsr','g_cpu.R[2] = 0u'),
            ('runtime_call_push_return(0x00001028u)','runtime_call_cancel_return(0x00001028u)')]:
            changed=text.replace(old,new,1)
            if changed==text:raise ValueError('missing authored mutation anchor: '+old)
            try:check_emission(changed,cpu)
            except ValueError:rejects+=1
            else:raise ValueError('changed operation/hook/timing accepted')
        for old,new in [('++g_insn_count[g_nds_active];','+ +g_insn_count[g_nds_active];'),
                        ('++g_insn_count[g_nds_active];','+/**/+g_insn_count[g_nds_active];'),
                        ('if (runtime_unwinding()) return;','if ( runtime_unwinding()) return;')]:
            changed=text.replace(old,new,1)
            if changed==text:raise ValueError('missing rendered-boundary mutation anchor')
            try:check_emission(changed,cpu)
            except ValueError:rendered_rejects+=1
            else:raise ValueError('changed rendered boundary accepted')
        marker=re.search(r'/\* 00001008  00001008 A [^\n]*? \*/',text)
        if not marker:raise ValueError('missing authored marker-line mutation anchor')
        changed=text[:marker.end()]+' g_cpu.R[0] = 0u; /* hidden */'+text[marker.end():]
        try:check_emission(changed,cpu)
        except ValueError:rendered_rejects+=1
        else:raise ValueError('executable code hidden between marker-line comments accepted')
    record={'authored_only':True,'source_snapshot':before,'accounting_sha256':ACCOUNTING_SHA,
        'executed_operation_sites':21,'producer_sites':2,'stop_functions_generated':False,
        'semantic_hook_timing_controls_rejected':rejects,'per_role_cycles':model['per_role_cycles'],
        'route_policy_compatibility_canonical_lf_sha256':ROUTE_POLICY_SHA,'route_policy_mutations_rejected':route_rejects,
        'rendered_boundary_rejects':rendered_rejects,'source_comparison':'exact-rendered-CRLF-LF-only',
        'original_execution':False,'live221_gate':'UNSATISFIED'}
    path=out/'post-classification-manifest.json'
    if path.exists():
        saved=json.loads(path.read_bytes())
        if {k:saved[k] for k in record}!=record or any(banks.digest(out/n)!=h for n,h in saved['files'].items()):
            raise ValueError('fresh authored recipe output required')
        return
    record['files']={p.name:banks.digest(p) for p in out.iterdir() if p.is_file()}
    with path.open('x',encoding='utf-8',newline='\n') as stream:stream.write(json.dumps(record,indent=2)+'\n')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,required=True);parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args();main(args.source.resolve(),args.out.resolve())
