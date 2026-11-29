"""Synthetic resident mappings and translator-output fixtures for the ARM gap policy."""
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import hashlib
import json
import re
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import extend_private_dev_boot as ext

BASE = 0x02000000


def put_branch(image, address, target, opcode=0xea000000):
    delta = target - (address+8)
    assert not (delta & 3) and -(1<<25) <= delta < (1<<25)
    off = address - BASE
    image[off:off+4] = (opcode | (delta//4 & 0xffffff)).to_bytes(4,'little')


class PlannerTests(unittest.TestCase):
    def plan(self, arms, pc, slots, budget, thumbs=()):
        known = {(BASE + i*4, 'arm') for i in arms} | {(BASE+a, 'thumb') for a in thumbs}
        result, stats = ext.resident_arm_gaps(known, BASE, slots*4, BASE+pc*4, budget)
        self.assertTrue(all(m == 'arm' and key not in known and BASE <= a <= BASE+(slots-1)*4
                            for key in result for a, m in [key]))
        return {(a-BASE)//4 for a,_ in result}, stats

    def test_shortest_complete_holes_before_long_edges(self):
        arms = [0,1,3,10,12,50,53,100,120]
        got, stats = self.plan(arms, 101, 130, 6)
        self.assertEqual(got,{101,2,11,51,52,121})
        self.assertEqual(stats['planned_complete_holes'],3)

    def test_scattered_run_edges_breadth_before_depth(self):
        self.assertEqual(self.plan([1,2,50,51,100,101], 52, 140, 3)[0], {3,52,102})
        self.assertEqual(self.plan([1,2,50,51,100,101], 52, 140, 6)[0], {3,4,52,53,102,103})

    def test_thumb_boundaries_and_actual_frontier(self):
        got, _ = self.plan([0,5,28], 20, 36, 16, thumbs=[10,20*4])
        self.assertIn(20,got)
        self.assertIn(1,got)
        self.assertTrue({2,3,4}.isdisjoint(got))

    def test_headroom_and_observed_key(self):
        with patch.object(ext, 'MAX_BANK_ENTRIES', 5):
            got, stats = self.plan([0,3,8,12], 1, 20, 8192)
            self.assertEqual(got,{1});self.assertEqual(stats['budget'],1)
            with self.assertRaises(ValueError):self.plan([0,2,3,8,12], 1, 20, 8192)
        with self.assertRaises(ValueError):self.plan([0], 0, 10, 10)
        with self.assertRaises(ValueError):ext.resident_arm_gaps(set(),BASE,7,BASE+4)
        with self.assertRaises(ValueError):ext.resident_arm_gaps(set(),BASE,16,BASE+2)

    def test_reported_scale_synthetic(self):
        known = {(BASE+4*i, 'arm') for i in range(296000) if i % 6 != 5}
        result, stats=ext.resident_arm_gaps(known, BASE, 296000*4, BASE+4*5)
        self.assertEqual(len(result),8192)
        self.assertEqual(stats['planned_complete_holes'],8192)
        self.assertGreater(stats['candidate_short_holes'],49000)
        self.assertTrue(result.keys().isdisjoint(known))

    def test_active_branch_28_then_distant_call_and_negative_branch(self):
        image = bytearray(16384)
        pc = BASE+4096
        put_branch(image,pc,pc+28)
        put_branch(image,pc+28,BASE+0x3000,0xeb000000) # BL, LR return candidate at PC+4
        put_branch(image,BASE+0x3000,BASE+0x400,0x1a000000) # conditional backward BNE
        got, stats = ext.resident_arm_gaps({(BASE,'arm')}, BASE,len(image),pc,source_bytes=image)
        self.assertTrue(all((a,'arm') in got for a in range(pc,pc+64*4,4)))
        self.assertTrue(all((a,'arm') in got for a in range(BASE+0x3000,BASE+0x3040,4)))
        self.assertIn((BASE+0x400,'arm'),got)
        self.assertEqual(stats['distinct_direct_targets'],3)
        self.assertEqual(stats['frontier_window_entries'],64)
        self.assertEqual(stats['branch_window_entries'],32)

    def test_known_bridge_and_excluded_branch_types(self):
        image = bytearray(16384); pc=BASE+256
        bridge=BASE+4096; dest=BASE+8192
        put_branch(image,pc,bridge);put_branch(image,bridge,dest)
        put_branch(image,pc+4,BASE+6144,0xfa000000) # BLX immediate, changes mode
        put_branch(image,pc+8,BASE+12288) # known Thumb halfword fences this destination
        put_branch(image,pc+12,BASE-4);put_branch(image,pc+16,BASE+len(image))
        put_branch(image,dest,bridge) # back edge terminates
        known={(bridge,'arm'),(BASE+12290,'thumb')}
        got,stats=ext.resident_arm_gaps(known,BASE,len(image),pc,source_bytes=image)
        self.assertNotIn((bridge,'arm'),got);self.assertIn((dest,'arm'),got)
        self.assertNotIn((BASE+6144,'arm'),got);self.assertNotIn((BASE+12288,'arm'),got)
        self.assertEqual(stats['distinct_direct_targets'],2)
        self.assertTrue(all(BASE <= a <= BASE+len(image)-4 for a,_ in got))

    def test_overlapping_holes_count_only_new_rows_and_obey_cap(self):
        image=bytes(400);pc=BASE+4
        known={(BASE,'arm'),(BASE+60*4,'arm'),(BASE+69*4,'arm'),(BASE+73*4,'arm')}
        got,stats=ext.resident_arm_gaps(known,BASE,len(image),pc,70,source_bytes=image)
        self.assertEqual(len(got),70)
        self.assertTrue(all((BASE+4*i,'arm') in got for i in range(61,69)))
        self.assertTrue(all((BASE+4*i,'arm') in got for i in range(70,73)))
        with self.assertRaises(ValueError):ext.resident_arm_gaps(known,BASE,len(image),pc,source_bytes=image[:-1])

    def test_frontier_path_scan_bounds_and_thumb_fence(self):
        image=bytearray(131072);pc=BASE
        for i in range(64):put_branch(image,pc+4*i,BASE+4096+i*512)
        result,stats=ext.frontier_arm_paths(set(),set(),BASE,image,pc,8192)
        self.assertEqual(len(result),512);self.assertEqual(stats['scanned_words'],512)
        result,stats=ext.frontier_arm_paths(set(),{BASE+8},BASE,image,pc,4)
        self.assertEqual(stats['frontier_window_entries'],2)
        self.assertEqual(len(result),4);self.assertNotIn((BASE+8,'arm'),result)


def emitted(bank, keys, empty=()):
    defs, rows = [], []
    for i,(a,mode) in enumerate(sorted(keys)):
        size = 0 if a in empty else 4 if mode == 'arm' else 2
        defs.append('static const NdsStaticValidation g_validation_%d = {0x%xu, %du, bytes, dependencies, 1u};' % (i,a,size))
        rows.append('{0x%xu, %du, guest_%d, &g_validation_%d},' % (a,mode=='thumb',i,i))
    return '\n'.join(defs)+'\nconst NdsDispatchEntry g_dispatch_%s[] = {\n'%bank+'\n'.join(rows)+'\n};\nconst unsigned g_dispatch_%s_len = %du;\n'%(bank,len(rows))


class PackageTests(unittest.TestCase):
    def test_two_retries_reach_exact_frontier_and_leave_peer_immutable(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);pkg=root/'pkg';run=pkg/'run';run.mkdir(parents=True);out=root/'out'
            pc=BASE+4;raw=bytes(range(128))*2
            (run/'process.json').write_text(json.dumps(dict(status='RETURNED',exit=86)))
            (run/'stderr.log').write_text('DEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n'%pc)
            images=[dict(load=BASE,bytes=len(raw)),dict(load=0x03800000,bytes=len(raw))]
            (pkg/'preparation.json').write_text(json.dumps(dict(images=images)))
            for cpu,bounds in enumerate(images):
                bank='authored_cpu%d'%cpu
                addresses = [BASE,BASE+12,BASE+20,BASE+64] if not cpu else [bounds['load']]
                header='[program]\nid="%s"\nauthoritative_entry_points=true\n'%bank
                entries=''.join('[[entry_point]]\naddr=%d\nmode="arm"\nname="authored"\nsize=4\n'%a for a in addresses)
                (pkg/('cpu%d.toml'%cpu)).write_text(header+entries)
                (pkg/('image%d.bin'%cpu)).write_bytes(raw)
                (pkg/(bank+'_dispatch.c')).write_text(emitted(bank,{(a,'arm') for a in addresses}))
                for name in ('image%d.inc'%cpu,'cpu%d_identity.c'%cpu,bank+'.c',bank+'.h'):
                    (pkg/name).write_text('/* authored */')
            for name in ('abi_globals.inc','profile.cmake','private_main.c'):(pkg/name).write_text('/* authored */')
            (pkg/'private_main.c').write_text('/* authored host descriptor */ p.instruction_limit=64000000000;p.wall_seconds=720;p.ipc.event_limit=12000000;')
            source=root/'translator';exe=source/'recompiler/build-ivalice/nds_recompile.exe';exe.parent.mkdir(parents=True);exe.write_bytes(b'stand-in')
            args=SimpleNamespace(source=source,package=pkg,run=run,out=out,fill_arm_gaps=True,follow_links=True,separate_bank=True)
            requests=[]
            def emit(cmd, **kwargs):
                self.assertIn('--validate-live-bytes',cmd)
                self.assertEqual(cmd[cmd.index('--inline-leaf-max-insns')+1],'0')
                self.assertEqual(Path(cmd[cmd.index('--bin')+1]).read_bytes(),raw)
                cfg=Path(cmd[cmd.index('--config')+1]).read_text()
                keys={(int(a),m) for a,m in re.findall(r'addr=(\d+)\nmode="(arm|thumb)"',cfg)}
                requests.append(keys)
                bad = {BASE+16} if len(requests)==1 else {pc} if len(requests)==2 else set()
                bank=cmd[cmd.index('--bank')+1]
                (out/(bank+'_dispatch.c')).write_text(emitted(bank,keys|{(BASE+240,'thumb')},bad))
                (out/(bank+'.c')).write_text('/* authored translator output */')
            pinned='b64d41cf1ef73fafe322d9df63dbdb9df7de27415986d1f2b6a77ec29b9c2055'
            def digest(data):return SimpleNamespace(hexdigest=lambda:pinned) if data==b'stand-in' else hashlib.sha256(data)
            with patch.object(ext,'DEFAULT_ROOT',root),patch.object(ext,'hashlib',SimpleNamespace(sha256=digest)), \
                 patch.object(ext.subprocess,'check_output',return_value='54967a4e26bcd6ad46445d51bab3214decc3fd59'), \
                 patch.object(ext.subprocess,'run',side_effect=emit):
                ext.prepare(args)
            self.assertEqual(len(requests),3)
            self.assertIn('p.instruction_limit=64000000000;', (out/'private_main.c').read_text())
            self.assertIn('p.wall_seconds=720;', (out/'private_main.c').read_text())
            self.assertIn('p.ipc.event_limit=12000000;', (out/'private_main.c').read_text())
            self.assertTrue((BASE+16,'arm') in requests[0] and (BASE+16,'arm') not in requests[1])
            self.assertEqual(requests[2],{(pc,'arm')})
            meta=json.loads((out/'preparation.json').read_text());report=meta['extension']
            self.assertGreater(report['resident_arm_gaps']['frontier_window_entries'],1)
            self.assertEqual(report['added_instructions'],1);self.assertTrue(report['frontier_only_fallback'])
            self.assertFalse(report['follow_direct_links']);self.assertEqual(report['same_mode_neighborhood_half_entries'],0)
            new=meta['extra_banks'][-1]
            self.assertEqual(new['source_sha256'],hashlib.sha256(raw).hexdigest())
            final=(out/(new['id']+'_dispatch.c')).read_text()
            self.assertEqual(ext.dispatch_keys(final),requests[2]);self.assertIn('bytes, dependencies, 1u',final)
            self.assertEqual(len(list(out.glob('translate0*.log'))),3)
            for name in ('image0.bin','image1.bin','authored_cpu0_dispatch.c','authored_cpu1_dispatch.c','cpu0.toml','cpu1.toml'):
                self.assertEqual((out/name).read_bytes(),(pkg/name).read_bytes())


if __name__ == '__main__':
    unittest.main()
