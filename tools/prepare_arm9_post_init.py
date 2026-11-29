"""Prepare verified post-loader prefixes and authored callback fixtures."""
import argparse
import json
from pathlib import Path
import struct
from arm9_pair_reference import branch_target
from arm9_symbol_names import naming_record
from prepare_arm9_loader import authored as loader_authored,prepare,partition


def merge_ranges(ranges):
    result=[]
    for a,n in sorted(ranges,key=lambda r:r[0]):
        if result and a<=result[-1][0]+result[-1][1]:result[-1][1]=max(result[-1][0]+result[-1][1],a+n)-result[-1][0]
        else:result.append([a,n])
    return result


def publication_checkpoint(candidate):
    """Checkpoint the observed maintenance-loop exit, before later stores."""
    audit=candidate['audit'];indexed={r['pc']:r['raw'] for r in candidate['rows']}
    last=max(i for i,e in enumerate(audit) if e['kind']=='cp15')
    instructions=[e['pc'] for e in audit[last+1:] if e['kind']=='instruction']
    for i,pc in enumerate(instructions[:-1]):
        w=indexed[pc]
        if w&0x0f000000==0x0a000000 and w>>28!=14 and branch_target(w,pc)<=pc:
            if instructions[i+1]!=pc+4:raise ValueError('maintenance loop has not exited')
            return pc+4
    raise ValueError('maintenance loop exit not established')


def extend_plan(plan,candidate):
    indexed={r['pc']:r for r in candidate['rows']};stop=candidate['fault']['pc']
    pcs={e['pc'] for e in candidate['audit'] if e['kind']=='instruction'}-{stop}
    combined={r['pc']:r for r in plan['rows']};combined.update({p:indexed[p] for p in pcs})
    transfers={};previous=None
    for e in candidate['audit']:
        if e['kind']!='instruction':continue
        if previous is not None:
            w=indexed[previous]['raw']
            computed=w&0x0c000000==0 and (w>>12)&15==15 and w&0x0ffffff0 not in (0x012fff10,0x012fff30)
            tail=w&0x0ffffff0==0x012fff10 and w&15!=14
            if (computed or tail) and e['pc']!=previous+4:transfers.setdefault(previous,set()).add(e['pc'])
        previous=e['pc']
    indirect={}
    for event in candidate['fault']['events']:
        if event['kind']==1:
            site=event['registers'][14]-4
            if indexed[site]['raw']&0x0ffffff0==0x012fff30:indirect.setdefault(site,set()).add(event['target'])
    old_case=plan['connected'];clear_entry=old_case['events'][-2]['target']
    plan=dict(plan,rows=list(combined.values()),stop=stop,
        call_targets=sorted(set(plan['call_targets'])|{e['target'] for e in candidate['fault']['events'] if e['kind']==1}),
        clearing_ranges=[r for r in old_case['write_ranges'] if 0x02000000<=r[0]<0x02400000],clearing_entry=clear_entry)
    writes=candidate['fault']['writes'];ranges=[]
    for a,v in writes:
        if ranges and a==ranges[-1][0]+ranges[-1][1]:ranges[-1][1]+=1
        else:ranges.append([a,1])
    plan['allowed_write_ranges']=merge_ranges(old_case['write_ranges']+ranges)
    plan['extensions']={'transfers':{p:sorted(ts) for p,ts in transfers.items()},'indirect_calls':{p:sorted(ts) for p,ts in indirect.items()},
        'tails':candidate['tail_targets'],'computed':candidate['computed_targets'],'publish_pc':publication_checkpoint(candidate)}
    return plan


def add_block_names(plan):
    bodies,_,_=partition(plan['rows'],plan['entry'],plan['stop'],plan['call_targets'],plan['extensions'])
    names=list(plan['names'])
    for address,words in bodies.items():
        if any(r['address']<=address<r['address']+r['size'] for r in names):continue
        names.append(naming_record(address,words,'arm9_initialization_path_{:08x}'.format(address),'candidate',
            ['verified runtime bytes','bounded connected path; no source-function or gameplay ownership claim']))
    plan['names']=names
    return plan


def authored():
    image,base,plan=loader_authored();image.extend(bytes(0x1000-len(image)))
    rows=list(plan['rows']);root=[];fixups=[];labels={}
    # Move authored root literals out of the newly connected instruction span.
    for r in plan['root_rows']:
        if r['pc'] in (base+12,base+16):
            rd=(r['pc']-base-12)//4
            r['raw']=0xE59F0000|(rd<<12)|(base+0x880+4*rd-r['pc']-8)
            struct.pack_into('<I',image,r['pc']-base,r['raw'])
    struct.pack_into('<2I',image,0x880,0x02180000,0x02180100)
    old=plan['names'][0]
    plan['names'][0]=naming_record(base,[r['raw'] for r in plan['root_rows']],old['name'],'observed_behavior',['authored extended fixture'])
    def add(pc,w):
        struct.pack_into('<I',image,pc-base,w);row={'pc':pc,'raw':w};rows.append(row);return row
    def branch(pc,target,cond=14,link=False):return (cond<<28)|0x0a000000|(int(link)<<24)|(((target-pc-8)//4)&0xffffff)
    literals=[]
    def literal(pc,rd,value):
        address=base+0x800+4*len(literals);literals.append(value)
        return add(pc,0xE59F0000|(rd<<12)|(address-pc-8))
    pc=plan['stop'];start=pc
    root.append(literal(pc,0,0x02180000));pc+=4;root.append(literal(pc,1,0x02180100));pc+=4
    loop=pc
    for word in (0xEE070F9A,0xEE070F35,0xEE070F3E,0xE2800020,0xE1500001):root.append(add(pc,word));pc+=4
    root.append(add(pc,branch(pc,loop,3)));pc+=4;publish=pc
    root.append(literal(pc,0,0x027ff100));pc+=4;root.append(literal(pc,1,0x11223344));pc+=4
    root.append(add(pc,0xE5801000));pc+=4;root.append(literal(pc,0,0x023ff100));pc+=4;root.append(add(pc,0xE5902000));pc+=4
    root.append(add(pc,0xE1D050B2));pc+=4
    root.append(literal(pc,0,base+0x700));pc+=4
    walker=base+0x500;cb1=base+0x580;cb2=base+0x5a0;application=base+0x600;worker=base+0x640;status=base+0x680;stop=worker+0x60
    root.append(add(pc,branch(pc,walker,link=True)));pc+=4;root.append(literal(pc,14,stop));pc+=4;root.append(literal(pc,6,application));pc+=4
    tail_site=pc;root.append(add(pc,0xE12FFF16));pc+=4
    walker_words=[0xE92D4070,0xE1A04000,0xE4946004,0xE3560000,branch(walker+16,walker+28,0),0xE12FFF36,branch(walker+24,walker+8),0xE8BD8070]
    application_words=[0xE92D4080,branch(application+4,worker,link=True),branch(application+8,application+0x100)]
    worker_words=[0xE92D4010,branch(worker+4,status,link=True),0xE3A00001,0xE3100000,0x908FF100,
        branch(worker+20,worker+0x100),branch(worker+24,worker+32),branch(worker+28,worker+40),
        0xE3A04000,branch(worker+36,stop),0xE3A04090,branch(worker+44,stop)]
    literal(cb1+4,1,0x027ff100)
    for a,words in [(walker,walker_words),(cb2,[0xE2823090,0xE12FFF1E]),
                    (application,application_words),(worker,worker_words),
                    (status,[0xE10F0000,0xE3801080,0xE121F001,0xE2000080,0xE12FFF1E])]:
        for i,w in enumerate(words):add(a+4*i,w)
    add(cb1,0xE3A02090);add(cb1+8,0xE3A00000);add(cb1+12,0xE7812100)
    add(cb1+16,0xE1C150B2);add(cb1+20,0xE12FFF1E)
    for i,v in enumerate(literals):struct.pack_into('<I',image,0x800+4*i,v)
    struct.pack_into('<3I',image,0x700,cb1,cb2,0)
    plan.update(rows=rows,root_rows=plan['root_rows']+root,stop=stop,clearing_entry=base+12,
        call_targets=plan['call_targets']+[walker,cb1,cb2,worker,status],
        allowed_write_ranges=plan['clearing_ranges']+[(0x01ff8000,32),(0x027e0000,32),(0x023ff100,4),(0x023fefe0,32)],
        extensions={'transfers':{tail_site:[application],worker+16:[worker+28]},'indirect_calls':{walker+20:[cb1,cb2]},
                    'tails':[application],'computed':[worker+28],'publish_pc':publish})
    return image,base,add_block_names(plan)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True);p.add_argument('--runtime-header',type=Path,required=True)
    args=p.parse_args();image,base,plan=authored();prepare(args.out,args.runtime_header,image,base,plan)
