"""Only the invented public copy/return plus existing producer fixture. No ROM input."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import prepare_authored_cpu_banks as banks
from native_arm_admission import metadata
from reference_source_guard import capture
from return_epilogue_profile import authored,check_private_emission
from result_classification_profile import instruction_section
from rendered_source import rendered_sha256

ROOT=Path(__file__).resolve().parents[1]
HEADER_CANONICAL_LF='1e5f48ad22c287bd5b2aa9ba58ce3061400891caed2e5ef5a6f07d7a91e98032'
EMISSION_PATH='tests/fixtures/return-epilogue-v1/emission.json'
EMISSION_SHA='c557a97c872dd8b940778fdb232f8cc5a203cefa1fe96996a30d86e8912a5ea2'
ORACLE_SOURCE_SHA='561d0971d11f6d1837f8c01fd3885bf3dca94839b23abfee6abdce2f46850909'
ORACLE_HEADER_SHA='7f2428b2b331e9c4dcc927b049a67cbbcdb201e2fe11e41ecf25f54f1d08cd6e'

def fixture(lower=False):
    data=authored(lower);image=bytearray(0x5104);base=0xf00
    words={row['pc']:row['word'] for row in data['record']['facts']}
    caller=data['caller'];words.update({caller['call_pc']:caller['call_word'],caller['prologue_pc']:caller['prologue_word'],caller['stop']:caller['stop_word']})
    for pc,word in words.items():struct.pack_into('<I',image,pc-base,word)
    struct.pack_into('<HH',image,0x6000-base,0xdf03,0x4770)
    pcs=data['producer']['pc']+data['post']['pc']+data['profile']['pc']
    assert len(pcs)==len(set(pcs))==25
    entries=[('instruction_%08x'%pc,pc,'arm',4) for pc in pcs]+[('unused_delay',0x6000,'thumb',4)]
    return (image,entries)

def fixture_include(data):
    vector=lambda seq:'{'+','.join(str(v)+'u' for v in seq)+'}'
    lines=['/* Invented public fixture metadata, not private original words. */']
    for name,rows in [('re_all_words',[[r['pc'],r['word']] for r in data['record']['facts']]),
                      ('re_post_roles',list(zip(data['post']['pc'],data['post']['words'])))]:
        lines.append('static const uint32_t %s[%d][2]={%s};'%(name,len(rows),','.join(vector(row) for row in rows)))
    sites=[]
    for pc,word in zip(data['post']['pc'],data['post']['words']):
        m=metadata(word);sites.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,NULL,0}'%
            (pc,word,m['reads'],m['writes'],m['flags_required'],m['kind'].upper(),m['register_list']))
    lines.append('static const IvnArmSite re_post_sites[21]={'+','.join(sites)+'};')
    lines.append('static const IvnArmEdge re_post_edges[23]={'+','.join(vector(e) for e in data['post']['edges'])+'};')
    for name,pc in [('RE_CLASSIFY_ENTRY',0xfd0),('RE_CALLBACK_ENTRY',0xfd8),('RE_MASK_ENTRY',0xfe8),
                    ('RE_COPY_PC',0x1000),('RE_RETURN_PC',0x1004),('RE_STOP_PC',0x1100),
                    ('RE_CALL_PC',0x10fc),('RE_PROLOGUE_PC',0xf00),('RE_CALL_WORD',data['caller']['call_word'])]:
        lines.append('#define %s %du'%(name,pc))
    return '\n'.join(lines)+'\n'

def generate(source,out):
    header=(source/'recompiler/armv4t/runtime_arm.h').read_bytes()
    if hashlib.sha256(header.replace(b'\r\n',b'\n')).hexdigest()!=HEADER_CANONICAL_LF:raise ValueError('checked timing/ABI header changed')
    independent=ROOT/'tests/fixtures/return-epilogue-v1/independent'
    for name,wanted in [('oracle.py',ORACLE_SOURCE_SHA),('packet01/vectors01.h',ORACLE_HEADER_SHA)]:
        if hashlib.sha256((independent/name).read_bytes()).hexdigest()!=wanted:raise ValueError('independent oracle bytes changed')
    before=capture(ROOT,('tools/prepare_authored_return_epilogue.py',))
    banks.BASE=0xf00;banks.prepare(source,out,fixture(),Path(__file__))
    # Preserve raw translator output. A mechanical identifier rename lets the
    # second invented register allocation link beside the independent fixture.
    lower=out/'lower-original'
    banks.prepare(source,lower,fixture(True),Path(__file__))
    for name in ('authored_cpu0.c','authored_cpu0_dispatch.c','cpu0_identity.c','authored_cpu0.h'):
        raw=(lower/name).read_bytes()
        renamed=raw.replace(b'authored_cpu0',b'return_lower_cpu0')
        target=out/('return_lower_cpu0.h' if name=='authored_cpu0.h' else 'lower_'+name)
        if target.exists():
            if target.read_bytes()!=renamed:raise ValueError('fresh lower output required')
        else:target.write_bytes(renamed)
    data=authored();pcs=data['producer']['pc']+data['post']['pc']+data['profile']['pc']
    expected=set(pcs+[0x6000,0x6002])
    for cpu in (0,1):
        text=(out/('authored_cpu%d.c'%cpu)).read_bytes().decode('utf-8')
        observed=[int(v,16) for v in re.findall(r'/\* ([0-9A-F]{8})  [0-9a-f]{8} [AT] ',text)]
        if len(observed)!=27 or set(observed)!=expected:raise ValueError('exact public25 ARM/two Thumb sites; all other stops undispatched')
        for pc in pcs:instruction_section(text,pc)
        lower_text=(lower/('authored_cpu%d.c'%cpu)).read_bytes().decode('utf-8')
        check_private_emission(lower_text,text,authored(True)['profile'])
    include=fixture_include(data);path=out/'return_epilogue_fixture.inc'
    if path.exists():
        if path.read_bytes().decode()!=include:raise ValueError('fresh authored output needed')
    else:
        with path.open('x',encoding='utf-8',newline='\n') as stream:stream.write(include)
    if capture(ROOT,('tools/prepare_authored_return_epilogue.py',))!=before:raise ValueError('authored source closure changed')
    return before

def accounting():
    raw=(ROOT/EMISSION_PATH).read_bytes()
    if not EMISSION_SHA or hashlib.sha256(raw).hexdigest()!=EMISSION_SHA:raise ValueError('reviewed authored emission pin required')
    return json.loads(raw)

def check_emission(text,cpu=0):
    for pc,wanted in accounting()['complete_emitted_sections_sha256'][str(cpu)].items():
        if rendered_sha256(instruction_section(text,int(pc)))!=wanted:raise ValueError('complete authored rendered emission differs')

def main(source,out):
    before=generate(source,out);semantic=rendered=0
    for cpu in (0,1):
        text=(out/('authored_cpu%d.c'%cpu)).read_bytes().decode();check_emission(text,cpu)
        for old,new in [('g_cpu.R[0] = _r_00001000;','g_cpu.R[1] = _r_00001000;'),
                        ('_rm_00001000 = g_cpu.R[9]','_rm_00001000 = g_cpu.R[8]'),
                        ('_b_00001004 + 32u','_b_00001004 + 28u'),
                        ('g_cpu.R[9] = bus_read_u32','g_cpu.R[6] = bus_read_u32'),
                        ('arm9_refill_cycles(_pc_00001004)','0u'),
                        ('g_cpu.R[13] = _fb_00001004;','g_cpu.R[13] = _b_00001004;')]:
            changed=text.replace(old,new,1)
            if changed==text:raise ValueError('missing semantic/timing mutation anchor: '+old)
            try:check_emission(changed,cpu)
            except ValueError:semantic+=1
            else:raise ValueError('changed semantic/timing emission accepted')
        for old,new in [('++g_insn_count[g_nds_active];','+ +g_insn_count[g_nds_active];'),
                        ('++g_insn_count[g_nds_active];','+/**/+g_insn_count[g_nds_active];'),
                        ('if (runtime_unwinding()) return;','if ( runtime_unwinding()) return;')]:
            changed=text.replace(old,new,1)
            if changed==text:raise ValueError('missing rendered-boundary anchor')
            try:check_emission(changed,cpu)
            except ValueError:rendered+=1
            else:raise ValueError('changed render accepted')
        marker=re.search(r'/\* 00001000  00001000 A [^\n]*? \*/',text)
        if not marker:raise ValueError('missing marker-line anchor')
        changed=text[:marker.end()]+' g_cpu.R[0] = 0u; /* hidden */'+text[marker.end():]
        try:check_emission(changed,cpu)
        except ValueError:rendered+=1
        else:raise ValueError('hidden marker-line code accepted')
    record={'authored_only':True,'source_snapshot':before,'emission_sha256':EMISSION_SHA,
        'independent_oracle_source_sha256':ORACLE_SOURCE_SHA,'independent_vector_header_sha256':ORACLE_HEADER_SHA,
        'semantic_timing_controls_rejected':semantic,'rendered_controls_rejected':rendered,
        'operation_sites':2,'producer_sites':23,'stop_generated':False,'original_execution':False}
    path=out/'return-epilogue-manifest.json'
    if path.exists():
        saved=json.loads(path.read_bytes())
        if any(saved[k]!=v for k,v in record.items()) or any(banks.digest(out/name)!=wanted for name,wanted in saved['files'].items()):raise ValueError('fresh authored recipe output required')
    else:
        record['files']={p.name:banks.digest(p) for p in out.iterdir() if p.is_file()}
        with path.open('x',encoding='utf-8',newline='\n') as stream:stream.write(json.dumps(record,indent=2)+'\n')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,required=True);parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--stage',choices=('generate','check'),default='check');args=parser.parse_args()
    (generate if args.stage=='generate' else main)(args.source.resolve(),args.out.resolve())
