"""Authored syntax/control-flow facts only; no decoder or private file input."""
import copy
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import private_overlay_loader_bridge as bridge
import private_overlay_loader_roots as scanner

BASE=0x02000000


def facts():
    calibrated=dict(address=BASE+0x100,load_callee=BASE+0x200,unload_callee=BASE+0x300)
    alternate=BASE+0x400;inner=BASE+0x500;sdk_image=BASE+0x600;chunks=BASE+0x800
    info,start,init_file,file_id,open_file,read_file,close_file,mem_size,sdk_size,chunk_size=[BASE+0x1000+i*0x100 for i in range(10)]
    data={}
    def add(address,specs,targets):
        rows=[]
        for index,spec in enumerate(specs):
            row=dict(spec,pc=address+index*4,raw=0xe1a00000,undefined=0)
            if index in targets:row['target']=targets[index]
            rows.append(row)
        data[address]=rows
    add(calibrated['load_callee'],bridge.loader_specs(calibrated['load_callee']),{6:info,10:sdk_image,17:start})
    add(alternate,bridge.wrapper_specs(alternate,calibrated['unload_callee'],inner),{})
    add(inner,bridge.loader_specs(inner,True),{6:info,12:chunks,18:start})
    add(sdk_image,bridge.image_specs(sdk_image),{4:init_file,7:file_id,11:open_file,17:sdk_size,20:mem_size,24:read_file,28:close_file,32:close_file})
    add(chunks,bridge.image_specs(chunks,True),{4:init_file,7:file_id,11:open_file,17:chunk_size,20:mem_size,33:read_file,37:close_file,45:close_file})
    add(sdk_size,bridge.size_specs(),{});add(chunk_size,bridge.size_specs(),{})
    known={(a,'arm')for a in data}|{(calibrated['unload_callee'],'arm')}
    known|={(r['target'],'arm')for rows in data.values()for r in rows if r['op']=='bl'}
    return data,calibrated,alternate,known


class BridgeTests(unittest.TestCase):
    def verify(self,data,c,a,known):
        return bridge.verify(lambda address,count:copy.deepcopy(data[address][:count]),c,a,known)

    def test_same_metadata_file_read_initializer_and_completed_chunk_loop(self):
        data,c,a,known=facts();result=self.verify(data,c,a,known)
        self.assertTrue(result['CPU0_id_forwarded'])
        self.assertTrue(result['uncompressed_only'])
        self.assertTrue(result['complete_read_before_initializer'])
        self.assertEqual(result['chunk_bytes'],2048)

    def test_id_or_cpu_forwarding_changed_fails(self):
        for address,index,field,value in ((BASE+0x400,9,'imm',1),(BASE+0x500,3,'srm',0),
                                          (BASE+0x500,5,'srm',2),(BASE+0x400,8,'srm',0)):
            data,c,a,known=facts();data[address][index][field]=value
            with self.subTest(index=index,field=field),self.assertRaises(ValueError):self.verify(data,c,a,known)

    def test_changed_metadata_read_open_or_initializer_cannot_bridge(self):
        for address,index in ((BASE+0x500,6),(BASE+0x500,18),(BASE+0x800,7),
                              (BASE+0x800,11),(BASE+0x800,33),(BASE+0x800,45)):
            data,c,a,known=facts();data[address][index]['target']=BASE+0x1f00
            known.add((BASE+0x1f00,'arm'))
            with self.subTest(address=address,index=index),self.assertRaises(ValueError):self.verify(data,c,a,known)

    def test_destination_extent_short_read_loop_or_return_changes_fail(self):
        for index,field,value in ((21,'moffset',8),(23,'imm',0),(29,'srm',7),
                                  (33,'cond',0),(34,'rn',7),(35,'target',BASE+0x800+176),
                                  (43,'target',BASE+0x800+176),(48,'regs',0x8010)):
            data,c,a,known=facts();data[BASE+0x800][index][field]=value
            with self.subTest(index=index,field=field),self.assertRaises(ValueError):self.verify(data,c,a,known)

    def test_bss_size_used_as_initialized_size_fails(self):
        data,c,a,known=facts();size=data[BASE+0x800][17]['target'];data[size][5]['moffset']=12
        with self.assertRaises(ValueError):self.verify(data,c,a,known)

    def test_missing_mode_helper_entry_or_undefined_fact_fails(self):
        data,c,a,known=facts();known.remove((BASE+0x800,'arm'));known.add((BASE+0x800,'thumb'))
        with self.assertRaises(ValueError):self.verify(data,c,a,known)
        data,c,a,known=facts();data[BASE+0x800][36]['undefined']=1
        with self.assertRaises(ValueError):self.verify(data,c,a,known)


def alternate_fixture():
    raw=bytearray(512);load=BASE;call=BASE+128;alternate=BASE+32;overlay=BASE+0x10000
    def b(pc,target,prefix=0xeb):return (prefix<<24)|(((target-pc-8)//4)&0xffffff)
    words={-44:0xe92d4008,-40:0xe5901008,-36:0xe3510000,-32:b(call-32,call-16,0x0a),
           -28:0xe3510002,-24:b(call-24,call+8,0x0a),-20:b(call-20,call+40,0xea),
           -16:0xe3a01003,-12:0xe5801008,-8:0xe59f0048,-4:0xe3a01001,0:b(call,alternate),
           4:0xe8bd8008,40:0xe59f101c,44:0xe5d11000,48:0xe3510007,
           52:b(call+52,call+64,0x1a),56:b(call+56,overlay+16),60:0xe8bd8008,
           64:b(call+64,overlay+60),68:0xe8bd8008,72:7,76:BASE+0x400}
    for off,w in words.items():struct.pack_into('<I',raw,128+off,w)
    known={(call+off,'arm')for off in words if off<72}
    row=dict(overlay_id=7,overlay_table_index=0,file_id=1,runtime_start=overlay,size=64,
             source_rom_offset=4096,overlay_sha256='authored version')
    return raw,known,[row],dict(address=alternate,sha256='authored bridge'),call,overlay


class AlternateCallbackTests(unittest.TestCase):
    def test_both_conditional_arms_include_last_initialized_instruction(self):
        raw,known,rows,proof,call,base=alternate_fixture()
        roots,rejected=scanner.alternate_state_roots(raw,BASE,known,rows,proof)
        self.assertFalse(rejected);self.assertEqual({r['address']for r in roots},{base+16,base+60})
        self.assertTrue(all(r['overlay_id']==7 and r['mode']=='arm'for r in roots))

    def test_bss_or_past_end_target_does_not_become_root(self):
        raw,known,rows,proof,call,base=alternate_fixture();pc=call+64
        struct.pack_into('<I',raw,pc-BASE,0xeb000000|(((base+64-pc-8)//4)&0xffffff))
        roots,rejected=scanner.alternate_state_roots(raw,BASE,known,rows,proof)
        self.assertFalse(roots);self.assertTrue(rejected)

    def test_wrong_id_flag_state_or_conditional_branch_fails(self):
        for off,value in ((72,8),(-4,0xe3a01000),(-16,0xe3a01002),(52,0xea000001)):
            raw,known,rows,proof,call,base=alternate_fixture();struct.pack_into('<I',raw,call-BASE+off,value)
            with self.subTest(offset=off):
                roots,rejected=scanner.alternate_state_roots(raw,BASE,known,rows,proof)
                self.assertFalse(roots);self.assertTrue(rejected)


if __name__=='__main__':unittest.main()
