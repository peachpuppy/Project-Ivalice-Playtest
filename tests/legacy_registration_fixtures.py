"""Build the authored R2 preparation used by the legacy inventory regression."""
import json
from pathlib import Path
import shutil
import tempfile

import arm9_r2_inventory as inventory
import prepare_private_overlay_roots as compiler
import test_arm9_r2_callbacks as emitter


O = emitter.BASE
R = emitter.CALLEE
TARGET = O+96
authored_bytes = emitter.basic_raw


def save(path, value):
    path.write_text(json.dumps(value))
    return inventory.digest(path.read_bytes())


def typed(address):
    return dict(address=address, mode='arm')


class R2Fixture:
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.package = self.root/'parent'
        self.package.mkdir()
        self.image = bytes(256)
        (self.package/'image0.bin').write_bytes(self.image)
        self.meta = dict(images=[dict(cpu=0, bytes=len(self.image), load=R)], extra_banks=[])
        parent_bank = self.add_caller(4, 1)
        prior = self.package
        self.flush()
        self.package = self.root/'child'
        shutil.copytree(prior, self.package)
        review_path = self.root/'review.json'
        self.review = dict(schema='ivalice-r2-object-callback-review-v1',
                           status='STATIC_REVIEWED_NOT_NEW_CALLBACK_EXECUTION', resident_load=R,
                           resident_sha256=inventory.digest(self.image), callee=R,
                           callback_register=2, record_callback_offset=0,
                           ranges=[dict(start=R, size=4, sha256=inventory.digest(self.image[:4]))])
        review_hash = save(review_path, self.review)
        request = dict(bank=parent_bank['id'], identity=inventory.callbacks.identity(parent_bank),
                       independent_review=str(review_path), independent_review_sha256=review_hash,
                       contract=dict(kind=inventory.callbacks.CONTRACT, callee=R, resident_sha256=inventory.digest(self.image)),
                       reached_entries=[typed(O)])
        self.request_path = self.root/'request.json'
        request_hash = save(self.request_path, request)
        plan = inventory.prepared.reproduce(prior, request, self.root)
        self.assertEqual(plan['typed_seeds'], [typed(TARGET)])
        self.anchor = 'copy_cpu0_5'
        bank = dict(parent_bank, id=self.anchor, root_evidence_kind=inventory.REVIEWED, entry_count=1,
                    evidence=str(self.package/'callback-review.json'))
        raw = authored_bytes(TARGET)
        name = bank['id']
        (self.package/(name+'.bin')).write_bytes(raw)
        compiler.write_config(self.package/(name+'.toml'), name, bank, raw, [typed(TARGET)])
        (self.package/(name+'_dispatch.c')).write_text(
            'static const uint8_t g_validation_target_bytes[] = {0x1Eu,0xFFu,0x2Fu,0xE1u};\n'
            f'static const NdsStaticValidation g_validation_target = {{0x{TARGET:08X}u, 4u, g_validation_target_bytes, 0, 0u}};\n'
            f'const NdsDispatchEntry g_dispatch_{name}[] = {{\n'
            f'    {{0x{TARGET:08X}u, 0u, target_body, &g_validation_target}},\n}};\n'
            f'const unsigned g_dispatch_{name}_len = 1u;\n')
        (self.package/(name+'.c')).write_text(
            f'/* 0x{TARGET:08X}  mode=arm  end=0x{TARGET+4:08X}  branches=1 */\nvoid target_body(void) {{\n'
            f'L_{TARGET:08X}:\n    /* {TARGET:08X}  {TARGET:08X} A bx r14 */\n'
            f'g_cpu.R[15]=0x{TARGET:08X}u;if(runtime_should_yield())return;\n}}\n')
        self.meta['extra_banks'].append(bank)
        self.anchor_report = Path(bank['evidence'])
        save(self.anchor_report, dict(schema='ivalice-reviewed-r2-callback-roots-v1',
             parent=str(prior), parent_preparation_sha256=inventory.digest((prior/'preparation.json').read_bytes()),
             bank=name, identity=inventory.callbacks.identity(bank), request=request,
             request_path=str(self.request_path), request_sha256=request_hash, review_sha256=review_hash,
             plan=plan, plan_sha256=inventory.prepared.batch.digest(plan), typed_seeds=plan['typed_seeds'],
             added_dispatch_entries=1))

    def add_caller(self, index, version):
        name = 'copy_cpu0_'+str(index)
        raw = authored_bytes(TARGET)
        report_path = self.package/(name+'-root.json')
        bank = dict(id=name, cpu=0, source_kind='owned_rom_overlay', overlay_table_index=version,
                    file_id=version+1, overlay_id=version+10, runtime_start=O, size=len(raw),
                    source_rom_offset=version*1024, source_start=version*1024,
                    overlay_sha256=inventory.digest(raw), entry_count=8,
                    root_evidence_kind='static_loader_direct_entry', evidence=str(report_path))
        self.meta['extra_banks'].append(bank)
        (self.package/(name+'.bin')).write_bytes(raw)
        source, dispatch = emitter.fixture_source('r2', authored_bytes(TARGET), (O,))
        for text, suffix in ((source,'.c'), (dispatch,'_dispatch.c')):
            (self.package/(name+suffix)).write_text(text.replace('copy_cpu0_4',name))
        identity = inventory.callbacks.identity(bank)
        roots = [dict(typed(O), **identity)]
        compiler.write_config(self.package/(name+'.toml'), name, bank, raw, roots)
        save(report_path, dict(schema='ivalice-static-overlay-loader-roots-v2',
                               resident_sha256=inventory.digest(self.image), roots=roots))
        return bank

    def flush(self):
        save(self.package/'preparation.json', self.meta)
