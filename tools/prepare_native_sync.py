"""Prepare private native peer banks from independently audited saved paths.

No ROM/BIOS input and no execution. Generated instructions, mappings and logs
are private. A bank is not a recovered source function or proof of boot order.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from arm9_memory_probe import private_paths
from arm7_admission_rules import ALL
from native_arm_admission import metadata
from probe_arm9_translation import UPSTREAM_COMMIT,digest
from arm9_pair_probe import TRANSLATOR_SHA256
from copied_word_provenance import copied_word_sources

KINDS={'data':'DATA','call':'CALL','return':'RETURN','tail':'TAIL','branch':'BRANCH',
       'load':'LOAD','store':'STORE','save_block':'SAVE_BLOCK','load_block':'LOAD_BLOCK',
       'store_block':'STORE_BLOCK','mrs':'MRS','msr':'MSR','exchange':'EXCHANGE'}

def generate(args):
    root=args.saved_root;out=args.out;source=args.source
    paths={k:root/v for k,v in {'peer':'arm7-sync-entry-20261102-04/sync-entry-private.json',
        'order':'native-sync-order-20261102-02/sync-order-private.json',
        'provenance':'arm7-entry-provenance-20261102-03/entry-provenance-private.json',
        'meta':'ipc-arm7-analysis-20261102-01/startup-ipc-private.json',
        'arm7':'ipc-arm7-analysis-20261102-01/main-arm7-private.bin',
        'arm9':'ipc-arm9-native-20261102-02/main-image-private.bin',
        'arm9_cases':'ipc-arm9-native-20261102-02/loader-reference-private.json'}.items()}
    private_paths(args.private_root,list(paths.values())+[out])
    if out.exists():raise ValueError('fresh private native output required')
    if subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()!=UPSTREAM_COMMIT:
        raise ValueError('pinned upstream differs')
    translator=source/'recompiler/build-ivalice/nds_recompile.exe'
    if digest(translator)!=TRANSLATOR_SHA256:raise ValueError('translator differs')
    inputs={k:digest(p) for k,p in paths.items()};load=lambda k:json.loads(paths[k].read_text())
    peer=load('peer');order=load('order');prov=load('provenance');meta=load('meta')
    if any(r['stop_reason']!='first synchronization store completed' or not r['physical_replay']['consistent'] or not r['entry_lr_unknown'] or r['entry_registers']['14'] is not None for r in peer['reports']):
        raise ValueError('entry/physical/unknown-input audit failed')
    if len(order['reports'])!=4 or sum(r['reason']=='poll exit reached' for r in order['reports'])!=2:
        raise ValueError('ordering expectations absent')
    arm7=paths['arm7'].read_bytes();arm9=paths['arm9'].read_bytes()
    if inputs['arm7']!=meta['image_sha256'] or inputs['arm7']!=prov['source_image_sha256']:raise ValueError('ARM7 identity differs')
    copied,_=copied_word_sources(prov['second_audit'],arm7,meta['image_base'])
    words={c:{} for c in (0,1)};edges={c:set() for c in (0,1)}
    for cpu,reports in ((0,order['reports']),(1,peer['reports'])):
        for report in reports:
            instructions=[e for e in report['audit'] if e['kind']=='instruction']
            for e in instructions:
                pc,w=e['pc'],e['raw'];metadata(w)
                if pc in words[cpu] and words[cpu][pc]!=w:raise ValueError('runtime instruction identity changes')
                words[cpu][pc]=w
            pcs=[e['pc'] for e in instructions]+[report['state']['pc']]
            edges[cpu].update(zip(pcs,pcs[1:]))
    groups={}
    for cpu in (0,1):
        for pc,w in words[cpu].items():
            if cpu==0:kind='arm9_wait';base=0x02000000;data=arm9
            elif meta['image_base']<=pc<meta['image_base']+len(arm7):kind='arm7_main';base=meta['image_base'];data=arm7
            else:
                kind='arm7_copied_'+format(pc&~0x7fff,'08x');base=pc&~0x7fff;data=None
                if any(pc+j not in copied for j in range(4)) or bytes(arm7[copied[pc+j]['source']-meta['image_base']] for j in range(4))!=struct.pack('<I',w):
                    raise ValueError('copied instruction lacks independent source provenance')
            group=groups.setdefault(kind,{'cpu':cpu,'base':base,'data':data,'words':{}});group['words'][pc]=w
    out.mkdir(parents=True);banks=[]
    for name,g in sorted(groups.items()):
        data=g['data']
        if data is None:
            data=bytearray(0x8000)
            for pc,w in g['words'].items():struct.pack_into('<I',data,pc-g['base'],w)
        (out/(name+'.bin')).write_bytes(data)
        config='[program]\nname="admitted native instructions"\nid="{}"\ncpu="arm{}"\nload_address={}\nsize={}\nentry_pc={}\nauthoritative_entry_points=true\n[identity]\nsha1="{}"\n'.format(name,9 if g['cpu']==0 else 7,g['base'],len(data),min(g['words']),hashlib.sha1(data).hexdigest())
        for pc in sorted(g['words']):config+='[[entry_point]]\naddr={}\nmode="arm"\nname="instruction_{:08x}"\nsize=4\n'.format(pc,pc)
        (out/(name+'.toml')).write_text(config)
        with (out/(name+'-translation.log')).open('wb') as log:
            subprocess.run([str(translator),'--config',str(out/(name+'.toml')),'--bin',str(out/(name+'.bin')),
                '--out',str(out),'--bank',name,'--validate-live-bytes','--inline-leaf-max-insns','0'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
        body=(out/(name+'.c')).read_text();records=re.findall(r'/\* ([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8}) A ',body)
        if len(records)!=len(g['words']) or {int(p,16) for p,_ in records}!=set(g['words']) or any(p.lower()!=s.lower() for p,s in records):
            raise ValueError('generated instruction ownership differs')
        if 'runtime_unimplemented_op(' in re.sub(r'/\*.*?\*/','',body,flags=re.S):raise ValueError('unlowered generated instruction')
        (out/(name+'_identity.c')).write_text('#include "runtime_arm.h"\nunsigned '+name+'_static_cpu(void){return NDS_STATIC_CPU;}\n')
        banks.append({'name':name,'cpu':g['cpu'],'instructions':len(g['words'])})
    manifest={'schema':1,'inputs':inputs,'tool_sha256':digest(Path(__file__)),'banks':banks,
        'cpu_compile_identity_required':True,'words':{c:sorted(v.items()) for c,v in words.items()},
        'edges':{c:sorted(v) for c,v in edges.items()},'supplied_wram_mode':3,
        'native_execution':False,'original_compilation':False,'bootstrap_directory':str(paths['arm9'].parent)}
    (out/'native-sync-plan-private.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'generated_only':True,'banks':len(banks),'instructions':[len(words[c]) for c in (0,1)],
        'native_execution':False},indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('private-root','saved-root','out','source'):p.add_argument('--'+n,type=Path,required=True)
    generate(p.parse_args())
