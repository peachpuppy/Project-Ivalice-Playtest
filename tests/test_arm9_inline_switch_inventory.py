"""Five authored adapter checks; no private ROM/package, compiler or game."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import arm9_inline_switch_inventory as plan
import arm_inline_switch_roots as inline
import test_arm_inline_switch_roots as fixtures

R=0x02000000
O=0x02300000


class InventoryTests(unittest.TestCase):
    def setUp(self):
        here=Path(__file__).resolve().parent/'fixtures';here.mkdir(exist_ok=True)
        self.temp=tempfile.TemporaryDirectory(prefix='authored-inline-',dir=here);self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name).resolve();self.package=self.root/'package';self.package.mkdir()
        self.meta={'images':[dict(cpu=0,load=R,bytes=256)],'extra_banks':[]}
        raw,keys,source=fixtures.fixture()
        self.image=bytes(raw);(self.package/'image0.bin').write_bytes(self.image)
        self.write('authored_cpu0',self.image,R,keys,source)

    def write(self,name,raw,load,keys,source,roots=None,authoritative=False):
        roots=set(keys if roots is None else roots)
        authoritative=authoritative or name=='authored_cpu0'
        text=(f'[program]\nid="{name}"\ncpu="arm9"\nload_address={load}\nsize={len(raw)}\nentry_pc={min(a for a,_ in roots)}\n'+
              ('authoritative_entry_points=true\n' if authoritative else '')+f'[identity]\nsha1="{hashlib.sha1(raw).hexdigest()}"\n')
        text+=''.join(f'[[entry_point]]\naddr={a}\nmode="{m}"\nname="static_root_{i}"\n'+(f'size={inline.links.WIDTH[m]}\n' if authoritative else '') for i,(a,m) in enumerate(sorted(roots)))
        config_file='cpu0.toml' if name=='authored_cpu0' else name+'.toml'
        (self.package/config_file).write_text(text)
        if name!='authored_cpu0':(self.package/(name+'.bin')).write_bytes(raw)
        if source is not None:(self.package/(name+'.c')).write_text(source)
        definitions=[];rows=[]
        for i,(a,m) in enumerate(sorted(keys)):
            width=inline.links.WIDTH[m];symbol=f'g_validation_{name}_{i}';values=raw[a-load:a-load+width]
            definitions.append('static const uint8_t '+symbol+'_bytes[] = {'+''.join(f'0x{v:02X}u,' for v in values)+'};')
            definitions.append(f'static const NdsStaticValidation {symbol} = {{0x{a:08X}u, {width}u, {symbol}_bytes, deps, 1u}};')
            rows.append(f'{{0x{a:08X}u, {int(m=="thumb")}u, fn_{i}, &{symbol}}},')
        (self.package/(name+'_dispatch.c')).write_text('\n'.join(definitions)+f'\nconst NdsDispatchEntry g_dispatch_{name}[] = {{\n'+'\n'.join(rows)+f'\n}};\nconst unsigned g_dispatch_{name}_len = {len(keys)}u;\n')

    def inspect(self,**kwargs):return plan.inspect(self.package,self.meta,private_root=self.root,**kwargs)

    def empty_resident(self,size=512):
        self.image=bytes(size);self.meta['images'][0]['bytes']=size
        (self.package/'image0.bin').write_bytes(self.image)
        self.write('authored_cpu0',self.image,R,{(R,'arm')},'')

    def overlay(self,name,ident,*,known_extra=(),kind='static_loader_direct_entry',roots=None,raw=None):
        with patch.object(fixtures,'BASE',O),patch.object(fixtures,'PC',O+32):data,known,source=fixtures.fixture()
        data=bytearray(data if raw is None else raw);data[-1]=ident
        roots={(O+32,'arm')} if roots is None else set(roots)
        known|=set(known_extra)
        row=dict(id=name,cpu=0,source_kind='owned_rom_overlay',runtime_start=O,size=len(data),source_rom_offset=4096+ident*256,
                 source_start=4096+ident*256,overlay_id=ident,file_id=ident+10,overlay_table_index=ident+20,
                 overlay_sha256=hashlib.sha256(data).hexdigest(),entry_count=len(known),root_evidence_kind=kind)
        report=dict(schema='ivalice-static-overlay-loader-roots-v2',resident_sha256=hashlib.sha256(self.image).hexdigest(),
                    roots=[dict({k:row[k] for k in plan.IDENTITY},address=a,mode=m) for a,m in roots])
        path=self.package/(name+'-proof.json');path.write_text(json.dumps(report));row['evidence']=str(path)
        self.write(name,bytes(data),O,known,source,roots)
        self.meta['extra_banks'].append(row)
        return row,bytes(data),known,source

    def test_resident_novel_arm_counts_and_cli_are_read_only(self):
        raw,known,source=fixtures.fixture();known|={(R+44,'arm'),(R+48,'thumb')}
        self.write('authored_cpu0',bytes(raw),R,known,source)
        result=self.inspect();group=result['groups'][0]
        self.assertEqual(group['case_entry_count'],3)
        self.assertEqual(group['novel_case_roots'],[dict(address=R+48,mode='arm'),dict(address=R+52,mode='arm')])
        (self.package/'preparation.json').write_text(json.dumps(self.meta))
        frozen={p.relative_to(self.root):p.read_bytes() for p in self.root.rglob('*') if p.is_file()}
        output=io.StringIO()
        with contextlib.redirect_stdout(output):plan.main(['--package',str(self.package),'--private-root',str(self.root)])
        self.assertTrue(json.loads(output.getvalue())['plan_only'])
        self.assertEqual(frozen,{p.relative_to(self.root):p.read_bytes() for p in self.root.rglob('*') if p.is_file()})

    def test_resident_slice_uses_correct_original_offset_and_base(self):
        with patch.object(fixtures,'BASE',R+256),patch.object(fixtures,'PC',R+288):raw,keys,source=fixtures.fixture()
        self.empty_resident();self.image=self.image[:256]+bytes(raw)
        (self.package/'image0.bin').write_bytes(self.image)
        self.write('authored_cpu0',self.image,R,{(R,'arm')},'')
        bank=dict(id='copy_cpu0_0',cpu=0,source_kind='resident_initial_image',source_image=0,
                  runtime_start=R+256,source_start=R+256,size=256,source_sha256=hashlib.sha256(self.image).hexdigest(),entry_count=len(keys))
        self.meta['extra_banks'].append(bank);self.write(bank['id'],bytes(raw),R+256,keys,source,authoritative=True)
        # The public resident extension retains the original program entry_pc.
        config=self.package/(bank['id']+'.toml')
        config.write_text(config.read_text().replace(f'entry_pc={R+288}',f'entry_pc={R}'))
        with patch.object(plan,'collect',wraps=inline.collect) as reused:result=self.inspect()
        self.assertTrue(any(call.args[3]==R+256 and call.args[2]==bytes(raw) for call in reused.call_args_list))
        self.assertEqual([r['address'] for r in result['groups'][0]['novel_case_roots']],[R+300,R+304,R+308])
        (self.package/(bank['id']+'.bin')).write_bytes(bytes(256))
        damaged=self.inspect()['groups'][0]
        self.assertFalse(damaged['novelty_known']);self.assertIsNone(damaged['novel_case_count'])
        self.assertIn('original offset',damaged['incomplete_banks'][0]['reason'])

    def test_same_address_overlay_versions_do_not_merge(self):
        self.empty_resident()
        a,_,_,_=self.overlay('copy_cpu0_0',7,known_extra={(O+44,'arm')})
        b,_,_,_=self.overlay('copy_cpu0_1',8)
        # Public history9be91e1 emitted v1 with the same identity/hash/root keys.
        proof=Path(a['evidence']);old=json.loads(proof.read_text())
        old['schema']='ivalice-static-overlay-loader-roots-v1';proof.write_text(json.dumps(old))
        result=self.inspect();overlays=[g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay']
        self.assertEqual([(g['identity']['overlay_id'],g['novel_case_count']) for g in overlays],[(7,2),(8,3)])
        self.assertEqual(result['novel_case_entries'],5)
        self.assertNotEqual(overlays[0]['identity']['overlay_sha256'],overlays[1]['identity']['overlay_sha256'])
        self.assertEqual(overlays[0]['novel_case_roots'][0]['address'],O+48)
        old['resident_sha256']='0'*64;proof.write_text(json.dumps(old))
        rejected={g['identity'].get('overlay_id'):g for g in self.inspect()['groups']}
        self.assertFalse(rejected[7]['novelty_known']);self.assertTrue(rejected[8]['novelty_known'])

    def test_observed_frontier_and_pruned_seed_bind_to_retained_original_rows(self):
        self.empty_resident()
        seeds={(O+32,'arm'),(O+44,'arm')}
        row,raw,known,source=self.overlay('copy_cpu0_0',9,kind='observed_frontier_cfg_entry',roots=seeds)
        # A same-version old bank owns one typed seed removed from novel dispatch.
        old=dict(row,id='copy_cpu0_1',root_evidence_kind=None,entry_count=1)
        self.write(old['id'],raw,O,{(O+44,'arm')},None,authoritative=True)
        self.meta['extra_banks'].append(old)
        parent=self.root/'observed-parent';run=parent/'run-01';run.mkdir(parents=True)
        (parent/'image0.bin').write_bytes(self.image)
        window=raw[32:48];hashes=[plan.overlay.fnv32(window[:n]) for n in (4,8,16)]
        prefix=dict(pc=O+32,thumb=0,size=16,hashes=hashes)
        (run/'process.json').write_text('{"status":"RETURNED","exit":86}')
        (run/'stderr.log').write_text('native copy prefix hashes=%x,%x,%x\nnative copy mapping unresolved available=16\nDEV_BOOT_STOP reason=missing native code cpu=0 pc=%08x mode=ARM\n'%(*hashes,O+32))
        observation=dict({k:row[k] for k in plan.IDENTITY},observation_kind='live_frontier_prefix',origin_run=str(run),frontier_prefix=prefix)
        evidence=self.package/'frontier.json';evidence.write_text(json.dumps(observation))
        report=dict(schema='ivalice-observed-overlay-root-v1',identity={k:row[k] for k in plan.IDENTITY},
            parent=str(parent),origin_run=str(run),evidence=str(evidence),root=dict(address=O+32,mode='arm'),
            typed_seeds=[dict(address=a,mode=m) for a,m in sorted(seeds)],added_dispatch_entries=len(known))
        Path(row['evidence']).write_text(json.dumps(report))
        result=self.inspect();group=next(g for g in result['groups'] if g['identity']['source_kind']=='owned_rom_overlay')
        self.assertEqual(group['banks'],['copy_cpu0_0']);self.assertEqual(len(group['registration_banks']),2)
        self.assertEqual(group['novel_case_count'],2)
        observation['frontier_prefix']['hashes'][0]^=1;evidence.write_text(json.dumps(observation))
        damaged=next(g for g in self.inspect()['groups'] if g['identity']['source_kind']=='owned_rom_overlay')
        self.assertFalse(damaged['novelty_known']);self.assertIsNone(damaged['novel_case_roots'])
        self.assertTrue(any('prefix identity' in r['reason'] for r in damaged['incomplete_banks']))

    def test_collector_is_verbatim_and_bad_root_bytes_or_relocation_reject(self):
        self.assertIs(plan.collect,inline.collect)
        path=self.package/'authored_cpu0_dispatch.c';text=path.read_text()
        first=self.image[32]
        path.write_text(text.replace(f'0x{first:02X}u,',f'0x{first^1:02X}u,',1))
        damaged=self.inspect()['groups'][0]
        self.assertFalse(damaged['novelty_known'])
        self.assertTrue(any('validation bytes' in r['reason'] for r in damaged['incomplete_banks']))
        path.write_text(text)
        self.meta['extra_banks'].append(dict(id='wram_cpu0_0',cpu=0,source_kind='loader_image_copy'))
        self.assertEqual(self.inspect()['skipped'][0]['bank'],'wram_cpu0_0')
        row,raw,_,_=self.overlay('copy_cpu0_0',5)
        row['source_start']+=4
        damaged=next(g for g in self.inspect()['groups'] if g['identity']['source_kind']=='owned_rom_overlay')
        self.assertFalse(damaged['novelty_known'])
        self.assertTrue(any('overlay input identity' in r['reason'] for r in damaged['incomplete_banks']))


    def test_real_base_filenames_and_compacted_identity_stay_independent(self):
        self.assertTrue((self.package/'cpu0.toml').is_file())
        self.assertFalse((self.package/'authored_cpu0.toml').exists())
        self.assertFalse((self.package/'authored_cpu0.bin').exists())
        original=(self.package/'cpu0.toml').read_text()
        self.assertIn('id="authored_cpu0"',original)
        # A correctly named alias cannot hide a bad real base config.
        (self.package/'authored_cpu0.toml').write_text(original)
        (self.package/'cpu0.toml').write_text(original.replace('id="authored_cpu0"','id="wrong_bank"'))
        result=self.inspect();self.assertFalse(result['groups'][0]['novelty_known'])
        self.assertIn('compiler input identity',result['skipped'][0]['reason'])
        (self.package/'cpu0.toml').write_text(original)
        self.empty_resident()
        first,_,_,_=self.overlay('copy_cpu0_0',7)
        self.overlay('copy_cpu0_1',8)
        # Historical same-version bank metadata survives, but bytes were compacted.
        compacted=dict(first,id='copy_cpu0_2',root_evidence_kind=None)
        self.meta['extra_banks'].append(compacted)
        result=self.inspect()
        groups={g['identity'].get('overlay_id'):g for g in result['groups']}
        self.assertFalse(groups[7]['novelty_known'])
        self.assertIsNone(groups[7]['novel_case_roots'])
        self.assertEqual(len(groups[7]['unregistered_in_verified_rows']),3)
        self.assertTrue(groups[8]['novelty_known']);self.assertEqual(groups[8]['novel_case_count'],3)
        self.assertEqual(result['known_novel_case_entries'],3)
        self.assertIsNone(result['novel_case_entries']);self.assertFalse(result['novelty_complete'])
        self.assertTrue(any(r['bank']=='copy_cpu0_2' for r in result['skipped']))


if __name__=='__main__':unittest.main()
