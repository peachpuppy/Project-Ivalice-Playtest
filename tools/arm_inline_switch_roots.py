"""Positive ARM CMP/ADDLS-PC inline branch or stack-return case roots."""
import re
import struct

import arm7_arm_coverage as arm
import prepare_private_resident_links as links

LABEL=re.compile(r'^L_([0-9A-Fa-f]{8}):\n[ \t]*/\* ([0-9A-Fa-f]{8})  ([0-9A-Fa-f]{8}) A (cmps|addls)\b[^\n]*\*/\n',re.M)
WRITE=re.compile(r'g_cpu\.R\[([^]]+)\]\s*(?:[+*/%&|^\-]?=(?!=)|\+\+|--)')


def collect(source,known,raw,load,*,max_cases=256):
    if type(max_cases) is not int or not 1<=max_cases<=256:raise ValueError('finite inline case bound required')
    if type(load) is not int or load%4 or not 0<=load<load+len(raw)<=0x100000000:
        raise ValueError('bounded aligned ARM source required')
    source=source.replace('\r\n','\n');mask,comments=links._code_mask(source);sites=[]
    for fn in arm._ARM_FUNCTION.finditer(source):
        if fn.start() not in comments or mask[fn.start(3):fn.end(3)]!=fn[3]:continue
        first,end=int(fn[1],16),int(fn[2],16)
        if first%4 or not load<=first<end<=load+len(raw):continue
        body=fn[4];labels=list(links.ALL_LABEL.finditer(body));rows={r.start():r for r in LABEL.finditer(body)}
        for index,label in enumerate(labels[:-1]):
            cmp=rows.get(label.start());following=labels[index+1];add=rows.get(following.start())
            if cmp is None or add is None or cmp[4]!='cmps' or add[4]!='addls':continue
            pc=int(cmp[1],16);dispatch=pc+4
            if (any(int(cmp[k],16)!=pc or int(add[k],16)!=dispatch for k in (1,2,3))
                    or (pc,'arm') not in known or (dispatch,'arm') not in known
                    or pc%4 or not first<=pc<dispatch+4<=end):continue
            offset=pc-load;compare,jump=struct.unpack_from('<2I',raw,offset)
            ri=(compare>>16)&15
            if compare&0xfff0f000!=0xe3500000 or ri==15 or jump!=(0x908ff100|ri):continue
            rotation=((compare>>8)&15)*2;imm=compare&255
            maximum=imm if not rotation else ((imm>>rotation)|(imm<<(32-rotation)))&0xffffffff
            if maximum+1>max_cases:continue
            table=dispatch+8;finish=table+4*(maximum+1)
            if not load<=table<finish<=load+len(raw):continue
            words=struct.unpack_from('<%dI'%(maximum+1),raw,table-load)
            kinds=[]
            for word in words:
                if word&0xff000000==0xea000000:kinds.append('direct_branch')
                elif word&0xffff0000==0xe8bd0000 and word&0x8000 and not word&0x2000:kinds.append('stack_return')
                else:break
            if len(kinds)!=len(words):continue
            stop=labels[index+2].start() if index+2<len(labels) else len(body)
            # Only real code labels/effects, not commented or quoted examples.
            a0=fn.start(4)+cmp.start();a1=fn.start(4)+add.start()
            if mask[a0:a0+len(label[0])]!=label[0] or mask[a1:a1+len(following[0])]!=following[0]:continue
            c=mask[fn.start(4)+cmp.end():fn.start(4)+following.start()]
            a=mask[fn.start(4)+add.end():fn.start(4)+stop]
            if any(not r.isdecimal() or int(r)!=15 for r in WRITE.findall(c+a)):continue
            ch,ah=f'{pc:08X}',f'{dispatch:08X}';cc,ac=links._compact(c),links._compact(a)
            if not all(piece in cc for piece in (
                f'g_cpu.R[15]=0x{ch}u;if(runtime_should_yield())return;',f'uint32_t_rn_{ch}=g_cpu.R[{ri}];',
                f'_r_{ch}=_rn_{ch}-0x{maximum:08X}u;',f'arm_set_nzcv_sub(_rn_{ch},0x{maximum:08X}u,_r_{ch});')):continue
            if not all(piece in ac for piece in (
                f'g_cpu.R[15]=0x{ah}u;if(runtime_should_yield())return;','if(arm_cond_passes_i(0x9u)){',
                f'_rm_{ah}=g_cpu.R[{ri}];',f'_op2_{ah}=_rm_{ah}<<2;',f'_rn_{ah}=0x{dispatch+8:08X}u;',
                f'_r_{ah}=_rn_{ah}+_op2_{ah};',f'_pc_{ah}=_r_{ah}&~3u;',f'runtime_dispatch(_pc_{ah});')):continue
            sites.append(dict(compare=pc,dispatch=dispatch,index_register=ri,maximum_index=maximum,
                              cases=[table+4*i for i in range(maximum+1)],case_kinds=kinds,function=fn[3]))
    roots={address for site in sites for address in site['cases']}
    return roots,sites
