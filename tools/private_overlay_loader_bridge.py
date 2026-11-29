"""Check a bounded alternate loader against a calibrated loader's file/ABI path.

The project-owned decoder supplies syntax only. These checks never evaluate
guest instructions or manufacture live observations. Only uncompressed images
are supported; their initialized size is distinct from BSS.
"""
import csv
import hashlib
import io
import struct
import subprocess


def reg(op, rd, src, cond=14):
    return dict(op=op, cond=cond, flags=0, rd=rd, immediate=0,
                srm=src, stype=0, sreg=0, samount=0)


def imm(op, rd, rn, value, cond=14):
    return dict(op=op, cond=cond, flags=int(op in ('cmp','tst')), rd=rd,
                rn=rn, immediate=1, imm=value)


def mem(rd, rn, offset, cond=14):
    return dict(op='ldr', cond=cond, flags=0, rd=rd, mrn=rn, moffset=offset,
                pre=1, add=1, wb=0, byte=0, mreg=0)


def block(op, regs, base=13, cond=14, pre=None, add=None, wb=1):
    return dict(op=op, cond=cond, flags=0, regs=regs, brn=base,
                bl_load=int(op=='ldm'), bl_wb=wb,
                bl_pre=int(op=='stm') if pre is None else pre,
                bl_add=int(op=='ldm') if add is None else add)


def branch(op='bl', target=None, cond=14):
    result=dict(op=op, cond=cond, flags=0, call=int(op=='bl'), undefined=0)
    if target is not None:
        result['target']=target
    return result


def compare(rn, src, cond=14):
    return dict(op='cmp', cond=cond, flags=1, rn=rn, immediate=0,
                srm=src, stype=0, sreg=0, samount=0)


def loader_specs(start, alternate=False):
    first=[block('stm',0x4000),imm('sub',13,13,44),reg('mov',3,0),reg('mov',2,1),
           imm('add',0,13,0),reg('mov',1,3),branch(),imm('cmp',0,0,0)]
    failure=[imm('add',13,13,44),imm('mov',0,0,0),block('ldm',0x8000)]
    success=[imm('add',0,13,0),branch(),imm('mov',0,0,1),imm('add',13,13,44),block('ldm',0x8000)]
    if alternate:
        failed=[dict(row,cond=0) for row in failure]
        return first+failed+[imm('add',0,13,0),branch(),imm('cmp',0,0,0)]+failed+success
    return first+[branch('b',start+52,0),imm('add',0,13,0),branch(),imm('cmp',0,0,0),
                  branch('b',start+64,1)]+failure+success


def image_specs(start, chunked=False):
    saved=0x43f8 if chunked else 0x4038
    info=4 if chunked else 5
    out=0x83f8 if chunked else 0x8038
    first=[block('stm',saved),imm('sub',13,13,80),reg('mov',info,0),imm('add',0,13,8),branch(),
           imm('add',0,13,0),reg('mov',1,info),branch(),imm('add',1,13,0),imm('add',0,13,8),
           block('ldm',6,1,pre=0,add=1,wb=0),branch(),imm('cmp',0,0,0),
           imm('add',13,13,80,0),imm('mov',0,0,0,0),block('ldm',out,cond=0),
           reg('mov',0,info),branch(),reg('mov',7 if chunked else 4,0),reg('mov',0,info),branch()]
    if not chunked:
        return first+[mem(1,info,4),imm('add',0,13,8),reg('mov',2,4),branch(),compare(4,0),
                      imm('add',0,13,8),branch('b',start+128,0),branch(),imm('add',13,13,80),
                      imm('mov',0,0,0),block('ldm',out),branch(),imm('mov',0,0,1),
                      imm('add',13,13,80),block('ldm',out)]
    return first+[mem(9,info,4),imm('mov',5,0,0),imm('mov',6,0,2048),imm('add',4,13,8),
                  imm('cmp',0,7,2048),reg('mov',8,6,12),imm('sub',7,7,2048,12),reg('mov',8,7,13),
                  reg('mov',0,4),reg('mov',1,9),reg('mov',2,8),reg('mov',7,5,13),branch(),compare(8,0),
                  branch('b',start+164,0),imm('add',0,13,8),branch(),imm('add',13,13,80),imm('mov',0,0,0),
                  block('ldm',out),imm('cmp',0,7,0),
                  dict(op='add',cond=12,flags=0,rd=9,rn=9,immediate=0,srm=8,stype=0,sreg=0,samount=0),
                  branch('b',start+100,12),imm('add',0,13,8),branch(),imm('mov',0,0,1),
                  imm('add',13,13,80),block('ldm',out)]


def wrapper_specs(start, unload, inner):
    return [block('stm',0x4010),reg('mov',4,0),imm('mvn',0,0,0),compare(4,0),block('ldm',0x8010,cond=0),
            imm('cmp',0,1,0),branch('b',start+32,0),branch(target=unload),reg('mov',1,4),imm('mov',0,0,0),
            branch(target=inner),block('ldm',0x8010)]


def size_specs():
    # Only the TST-equal (uncompressed) path is admitted. NE-only transforms
    # cannot modify flags, PC or the metadata pointer; they do not execute here.
    return [mem(1,0,28),dict(reg('mov',2,1),stype=1,samount=24),imm('tst',0,2,1),
            dict(op='mov',cond=1,flags=0,rd=0),dict(op='mov',cond=1,flags=0,rd=0),
            mem(0,0,8,0),dict(op='bx',cond=14,flags=0,rm=14)]


def check_rows(rows, specs):
    if len(rows)!=len(specs):
        raise ValueError('loader proof instruction count differs')
    for index,(row,spec) in enumerate(zip(rows,specs)):
        if row.get('undefined') or any(row.get(key)!=value for key,value in spec.items()):
            raise ValueError('unsupported loader semantics at instruction '+str(index))


def verify(get_rows, calibrated, alternate, known):
    """Mechanically tie ABI, metadata lookup, file reads and completion together.

    get_rows(address,count) must return bound, contiguous ARM syntax facts.
    No repeated scene or new live-match calibration is substituted for this
    proof. The existing calibrated metadata/file helpers are shared verbatim.
    """
    used=[]
    def obtain(address,specs):
        if (address,'arm') not in known:
            raise ValueError('registered loader/helper entry required')
        rows=get_rows(address,len(specs));check_rows(rows,specs)
        used.extend(rows)
        return rows
    sdk=obtain(calibrated['load_callee'],loader_specs(calibrated['load_callee']))
    outer=get_rows(alternate,12)
    if len(outer)!=12:
        raise ValueError('alternate wrapper missing')
    inner_address=outer[10]['target']
    obtain(alternate,wrapper_specs(alternate,calibrated['unload_callee'],inner_address))
    inner=obtain(inner_address,loader_specs(inner_address,True))
    if (sdk[6]['target'],sdk[17]['target'])!=(inner[6]['target'],inner[18]['target']):
        raise ValueError('alternate metadata lookup/initializer differs from calibrated loader')
    standard=obtain(sdk[10]['target'],image_specs(sdk[10]['target']))
    chunks=obtain(inner[12]['target'],image_specs(inner[12]['target'],True))
    obtain(standard[17]['target'],size_specs())
    for left,right in ((4,4),(7,7),(11,11),(20,20),(24,33),(28,37),(32,45)):
        if standard[left]['target']!=chunks[right]['target']:
            raise ValueError('alternate file identity/read/close primitive differs')
    obtain(chunks[17]['target'],size_specs())
    for row in used:
        if row['op']=='bl' and (row['target'],'arm') not in known:
            raise ValueError('registered file/initializer callee required')
    digest=hashlib.sha256(b''.join(struct.pack('<2I',r['pc'],r['raw']) for r in used)).hexdigest()
    return dict(schema='ivalice-overlay-loader-bridge-v1',address=alternate,inner=inner_address,
                calibrated_loader=calibrated['address'],metadata_lookup=inner[6]['target'],
                initializer=inner[18]['target'],image_reader=inner[12]['target'],chunk_bytes=2048,
                uncompressed_only=True,CPU0_id_forwarded=True,complete_read_before_initializer=True,
                success_path_only=True,failure_returns_before_initializer=True,
                checked_instruction_count=len(used),sha256=digest)


def decoder_reader(executable, raw, load):
    """Bound decoder facts to caller-owned image bytes; never pass a ROM path."""
    def read(address,count):
        offset=address-load;size=count*4
        if address%4 or not 0<=offset<=len(raw)-size:
            raise ValueError('loader decoder range outside resident image')
        result=subprocess.run([str(executable),'arm',str(address)],input=raw[offset:offset+size],
                              capture_output=True,check=True,timeout=30)
        rows=[{k:v if k=='op' else int(v) for k,v in row.items()}
              for row in csv.DictReader(io.StringIO(result.stdout.decode('utf-8')),delimiter='\t')]
        if len(rows)!=count or any(r['pc']!=address+i*4 or r['raw']!=struct.unpack_from('<I',raw,offset+i*4)[0]
                                  for i,r in enumerate(rows)):
            raise ValueError('decoder facts differ from bound resident bytes')
        return rows
    return read
