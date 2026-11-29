"""Translate only a fixed synthetic two-site classification fixture. No private input."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

import prepare_authored_cpu_banks as banks
from reference_source_guard import capture
from rendered_source import rendered_form, rendered_sha256
from result_classification_profile import instruction_section

ROOT = Path(__file__).resolve().parents[1]
ORACLE_SHA = 'd527c1f929ebfad785054d74514604fcfaf049382895ebe23e68fba930a67d5f'
ACCOUNTING_PATH = 'tests/fixtures/result-classification-v2/accounting.json'
ACCOUNTING_SHA = 'e26749b9656da3638e41fb2d68f1bd564e00dfb1d04b8a8868386034ba964b32'
COPY_TAIL = '''uint32_t _rm_00001000 = g_cpu.R[0];
uint32_t _op2_00001000;
uint32_t _co_00001000;
_op2_00001000 = _rm_00001000;
_co_00001000 = cpsr_c();
uint32_t _r_00001000;
_r_00001000 = _op2_00001000;
arm_set_nzc_logic(_r_00001000, _co_00001000);
g_cpu.R[6] = _r_00001000;
g_cpu.R[15] = 0x00001004u;'''
# Exact pinned-renderer indentation/tail separator, not whitespace equivalence.
COPY_TAIL = COPY_TAIL.replace('\n','\n    ') + '\n    '


def fixture():
    image = bytearray(0x5004)
    # Invented public addresses/register allocation, not a private source mapping.
    struct.pack_into('<III', image, 0, 0xe1b06000, 0x1a00000d, 0xe3500000)
    struct.pack_into('<I', image, 0x40, 0xe3500000)
    struct.pack_into('<2H', image, 0x5000, 0xdf03, 0x4770)
    entries = [('classify_copy', 0x1000, 'arm', 4),
               ('classify_branch', 0x1004, 'arm', 4),
               ('unused_delay', 0x6000, 'thumb', 4)]
    return image, entries


def check_copy_tail(text):
    text = rendered_form(text)
    # Generation must not turn either successor into executable coverage.
    records = re.findall(r'/\* ([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8}) [AT] ', text)
    if {int(pc, 16) for pc, _ in records} != {0x1000, 0x1004, 0x6000, 0x6002}:
        raise ValueError('unexpected synthetic instruction coverage')
    body = text.split('/* 00001000 ', 1)[1].split('runtime_tick(', 1)[0]
    start = 'uint32_t _rm_00001000'
    if body.count(start) != 1 or rendered_form(body[body.index(start):]) != rendered_form(COPY_TAIL):
        raise ValueError('exact unshifted synthetic copy/logic-hook/PC tail required')


def accounting():
    raw = (ROOT / ACCOUNTING_PATH).read_bytes()
    if hashlib.sha256(raw).hexdigest() != ACCOUNTING_SHA:
        raise ValueError('independent synthetic accounting oracle changed')
    return json.loads(raw)


def canonical_source_digest(raw):
    return hashlib.sha256(raw.replace(b'\r\n', b'\n')).hexdigest()


def check_emission(text):
    check_copy_tail(text)
    expected = accounting()['emitted_sections_sha256']
    for name, pc in [('copy',0x1000),('branch',0x1004)]:
        digest = rendered_sha256(instruction_section(text,pc))
        if digest != expected[name]:
            raise ValueError('complete synthetic ' + name + ' body/timing differs')


def main(source, out):
    oracle = ROOT / 'tests/fixtures/result-classification-v1/oracle.inc'
    if hashlib.sha256(oracle.read_bytes()).hexdigest() != ORACLE_SHA:
        raise ValueError('literal synthetic oracle changed')
    model = accounting()
    header = source / 'recompiler/armv4t/runtime_arm.h'
    if canonical_source_digest(header.read_bytes()) != model['checked_runtime_header_canonical_lf_sha256']:
        raise ValueError('checked runtime timing/ABI header differs')
    before = capture(ROOT, ('tools/prepare_authored_result_classification.py',))
    image, entries = fixture()
    banks.BASE = 0x1000  # Local authored generation only; no original tool changes.
    banks.prepare(source, out, (image, entries), Path(__file__))
    timing_rejects = 0; rendered_rejects = 0
    for cpu in (0, 1):
        text = (out / ('authored_cpu%d.c' % cpu)).read_bytes().decode('utf-8')
        check_emission(text)
        for old in ['arm9_cycle_combine(_code_00001000, _data_00001000, _int_00001000, 0u)',
                    'arm9_refill_cycles(0x00001040u)',
                    'arm9_cycle_combine(_code_00001004, _data_00001004, _int_00001004, 0u)',
                    'arm_cond_passes_i(0x1u)']:
            changed = text.replace(old, '2u', 1)
            if changed == text:
                raise ValueError('synthetic timing/condition control missing')
            try:
                check_emission(changed)
            except ValueError:
                timing_rejects += 1
            else:
                raise ValueError('changed timing/condition accepted')
        for old,new in [('++g_insn_count[g_nds_active];','+ +g_insn_count[g_nds_active];'),
                        ('++g_insn_count[g_nds_active];','+/**/+g_insn_count[g_nds_active];'),
                        ('if (runtime_unwinding()) return;','if ( runtime_unwinding()) return;')]:
            changed=text.replace(old,new,1)
            if changed==text:raise ValueError('missing rendered-boundary mutation anchor')
            try:check_emission(changed)
            except ValueError:rendered_rejects+=1
            else:raise ValueError('changed rendered boundary accepted')
        marker=re.search(r'/\* 00001000  00001000 A [^\n]*? \*/',text)
        if not marker:raise ValueError('missing authored marker-line mutation anchor')
        changed=text[:marker.end()]+' g_cpu.R[0] = 0u; /* hidden */'+text[marker.end():]
        try:check_emission(changed)
        except ValueError:rendered_rejects+=1
        else:raise ValueError('executable code hidden between marker-line comments accepted')
    manifest = out / 'result-classification-manifest.json'
    if manifest.exists():
        saved = json.loads(manifest.read_text())
        if saved['sources'] != before or saved['oracle_sha256'] != ORACLE_SHA or \
                saved['accounting_sha256'] != ACCOUNTING_SHA or \
                any(banks.digest(out / name) != digest for name, digest in saved['files'].items()):
            raise ValueError('fresh authored output required')
        return
    seed, result = model['seed'], model['expected']
    values = {'CYCLE_SEED0': seed['cycles_cpu0'], 'CYCLE_SEED1': seed['cycles_cpu1'],
              'COMPILED_SEED0': seed['compiled_cpu0'], 'COMPILED_SEED1': seed['compiled_cpu1'],
              'PATH_SEED0': int(seed['path_cpu0'], 0), 'PATH_SEED1': int(seed['path_cpu1'], 0),
              'COPY_CYCLE_DELTA': result['after_copy_cycles_cpu0'] - seed['cycles_cpu0'],
              'ZERO_CYCLE_DELTA': model['zero_outcome_cycle_delta'],
              'NONZERO_CYCLE_DELTA': model['nonzero_outcome_cycle_delta'],
              'COPY_PATH': int(result['after_copy_path_cpu0'], 0),
              'FINAL_PATH': int(result['final_path_cpu0'], 0)}
    (out / 'classification_accounting.inc').write_text(''.join(
        '#define CLASSIFICATION_%s UINT64_C(%d)\n' % (name, value) for name, value in values.items()))
    if capture(ROOT, ('tools/prepare_authored_result_classification.py',)) != before:
        raise ValueError('authored source closure changed')
    manifest.write_text(json.dumps({'authored_only': True, 'sources': before,
        'oracle_sha256': ORACLE_SHA, 'accounting_sha256': ACCOUNTING_SHA,
        'timing_condition_rejects': timing_rejects, 'executed_sites': 2,
        'rendered_boundary_rejects':rendered_rejects,'source_comparison':'exact-rendered-CRLF-LF-only',
        'files': {p.name: banks.digest(p) for p in out.iterdir() if p.is_file()},
        'successor_sites_generated': False, 'original_live_gate': 'UNSATISFIED'}, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    main(args.source.resolve(), args.out.resolve())
