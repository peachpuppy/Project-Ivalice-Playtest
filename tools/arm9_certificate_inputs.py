"""Strict ARM snapshot/decoder identity for proof tools; no decoder execution."""
import csv
import struct

def load_arm_rows(path):
    rows={}
    with path.open() as stream:
        reader=csv.DictReader(stream,delimiter='\t')
        if not reader.fieldnames or not {'pc','raw','op'}.issubset(reader.fieldnames):raise ValueError('decoder columns missing')
        for original in reader:
            try:r={k:v if k in ('op','mode') else int(v) for k,v in original.items()}
            except (ValueError,TypeError):raise ValueError('malformed decoder integer') from None
            if r['pc'] in rows:raise ValueError('duplicate decoder address')
            rows[r['pc']]=r
    return rows

def validate_arm_rows(image,indexed,used,base=0x02000000):
    for pc in set(used):
        if pc not in indexed:raise ValueError('decoder instruction missing from snapshot view')
        r=indexed[pc]
        if type(pc) is not int or pc%4 or not base<=pc<=base+len(image)-4 or r.get('pc')!=pc:
            raise ValueError('decoder address outside/aligned differently from image')
        if type(r.get('raw')) is not int or not 0<=r['raw']<=0xffffffff or r['raw']!=struct.unpack_from('<I',image,pc-base)[0]:
            raise ValueError('decoded bytes differ from saved image')
        if r.get('mode','arm')!='arm' or any(r.get(k,4)!=4 for k in ('width','pair_bytes')) or r.get('continuation_half',0):
            raise ValueError('decoder mode/width differs from ARM snapshot')
