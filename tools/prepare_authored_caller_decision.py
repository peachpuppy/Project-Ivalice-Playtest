"""Invented caller fixtures only; never read a private input or original bank."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import prepare_authored_cpu_banks as banks
from reference_source_guard import capture
from result_classification_profile import instruction_section
from rendered_source import rendered_sha256

ROOT=Path(__file__).resolve().parents[1]
HEADER_SHA='1e5f48ad22c287bd5b2aa9ba58ce3061400891caed2e5ef5a6f07d7a91e98032'
EMISSION_PATH='tests/fixtures/caller-decision-v1/emission.json'
EMISSION_SHA='c4107ad5ef0a78d183f50f49ca1c41b4538628c3b70585e1782e782f5a6e4c94'
WORDS={0x1000:0xe1a00009,0x1004:0xe8bd83f8,
       0x1100:0xe3500000,0x1104:0xd8bd81f0,
       0x5000:0xe3500000,0x5004:0xd8bd8554}


def fixture():
    image=bytearray(0x5104)
    for pc,word in WORDS.items():struct.pack_into('<I',image,pc-0xf00,word)
    struct.pack_into('<HH',image,0x6000-0xf00,0xdf03,0x4770)
    entries=[('instruction_%08x'%pc,pc,'arm',4) for pc in sorted(WORDS)]
    return image,entries+[('unused_delay',0x6000,'thumb',4)]


def accounting():
    raw=(ROOT/EMISSION_PATH).read_bytes()
    if hashlib.sha256(raw).hexdigest()!=EMISSION_SHA:raise ValueError('reviewed authored emission pin differs')
    return json.loads(raw)


def check_emission(text,cpu):
    for pc,wanted in accounting()['complete_rendered_sections_sha256'][str(cpu)].items():
        if rendered_sha256(instruction_section(text,int(pc)))!=wanted:
            raise ValueError('complete rendered caller/parent component body differs')


def mutation_controls(text,cpu):
    rejected=0
    for pc,old,new in (
        (0x1100,'arm_set_nzcv_sub','arm_set_nz'),
        (0x1104,'arm_cond_passes_i(0xdu)','arm_cond_passes_i(0x0u)'),
        (0x1104,'_b_00001104 + 24u','_b_00001104 + 20u'),
        (0x1104,'g_cpu.R[4] = bus_read_u32','g_cpu.R[5] = bus_read_u32'),
        (0x1104,'arm9_refill_cycles(_pc_00001104)','0u'),
        (0x1104,'g_cpu.R[13] = _fb_00001104;','g_cpu.R[13] = _b_00001104;'),
        (0x1104,'++g_insn_count[g_nds_active];','g_insn_count[g_nds_active] += 0u;'),
        (0x1104,'++g_insn_count[g_nds_active];','+ +g_insn_count[g_nds_active];'),
        (0x1104,'++g_insn_count[g_nds_active];','+/**/+g_insn_count[g_nds_active];'),
        (0x1104,'if (runtime_unwinding()) return;','if ( runtime_unwinding()) return;')):
        section=instruction_section(text,pc)
        if old not in section:raise ValueError('missing actual emitted mutation anchor: '+old)
        changed=text.replace(section,section.replace(old,new,1),1)
        try:check_emission(changed,cpu)
        except ValueError:rejected+=1
        else:raise ValueError('changed semantic/timing/rendered body was accepted')
    marker=re.search(r'/\* 00001100  00001100 A [^\n]*? \*/',text)
    if not marker:raise ValueError('missing complete CMP marker line')
    changed=text[:marker.end()]+' g_cpu.R[0] = 0u; /* hidden */'+text[marker.end():]
    try:check_emission(changed,cpu)
    except ValueError:rejected+=1
    else:raise ValueError('hidden marker-line code was accepted')
    return rejected


def generate(source,out):
    header=(source/'recompiler/armv4t/runtime_arm.h').read_bytes()
    if hashlib.sha256(header.replace(b'\r\n',b'\n')).hexdigest()!=HEADER_SHA:
        raise ValueError('pinned authored ABI/timing header changed')
    before=capture(ROOT,('tools/prepare_authored_caller_decision.py','tools/caller_decision_profile.py'))
    from caller_decision_profile import authored
    public=authored()
    if any(WORDS[pc]!=word for pc,word in zip(public['profile']['pc'],public['profile']['words'])) or \
       WORDS[0x1004]!=public['parent']['words'][1]:raise ValueError('complete authored source family differs')
    accounting()
    banks.BASE=0xf00
    banks.prepare(source,out,fixture(),Path(__file__))
    sections={};expected=set(WORDS)|{0x6000,0x6002};rejected=0
    for cpu in (0,1):
        raw=(out/('authored_cpu%d.c'%cpu)).read_bytes();text=raw.decode('utf-8')
        check_emission(text,cpu)
        rejected+=mutation_controls(text,cpu)
        seen=[int(v,16) for v in re.findall(r'/\* ([0-9A-F]{8})  [0-9a-f]{8} [AT] ',text)]
        if len(seen)!=8 or set(seen)!=expected:raise ValueError('exact six ARM/two unused Thumb sites required; no successors')
        sections[str(cpu)]={str(pc):rendered_sha256(instruction_section(text,pc)) for pc in WORDS}
        for name in ('authored_cpu%d.c'%cpu,'authored_cpu%d_dispatch.c'%cpu,
                     'authored_cpu%d.h'%cpu,'cpu%d_identity.c'%cpu):
            original=(out/name).read_bytes()
            renamed=original.replace(('authored_cpu%d'%cpu).encode(),('caller_decision_cpu%d'%cpu).encode())
            target=out/('caller_decision_cpu%d.h'%cpu if name.endswith('.h') else 'caller_'+name)
            if target.exists():
                if target.read_bytes()!=renamed:raise ValueError('fresh authored output required')
            else:
                with target.open('xb') as stream:stream.write(renamed)
    if capture(ROOT,('tools/prepare_authored_caller_decision.py','tools/caller_decision_profile.py'))!=before:
        raise ValueError('authored source/import closure changed during generation')
    path=out/'caller-decision-authored-manifest.json'
    record={'schema':1,'authored_only':True,'original_inputs':False,'source_snapshot':before,
            'instructions':{str(pc):word for pc,word in WORDS.items()},
            'complete_rendered_sections_sha256':sections,'header_canonical_LF_sha256':HEADER_SHA,
            'semantic_mask':0x8554,'strict_parent_mask':0x83f8,'strict_child_mask':0x81f0,
            'actual_emission_mutants_rejected':rejected,
            'successor_bodies_generated':False,'original_execution':False}
    if path.exists():
        saved=json.loads(path.read_text(encoding='utf-8'))
        if any(saved[k]!=v for k,v in record.items()) or any(banks.digest(out/n)!=h for n,h in saved['files'].items()):
            raise ValueError('fresh authored manifest/output required')
    else:
        record['files']={p.name:banks.digest(p) for p in out.iterdir() if p.is_file()}
        with path.open('x',encoding='utf-8',newline='\n') as stream:json.dump(record,stream,indent=2);stream.write('\n')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    a=p.parse_args();generate(a.source.resolve(),a.out.resolve())
