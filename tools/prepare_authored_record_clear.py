"""Authored-only extension of the public EXMEM fixture, never a ROM input."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from reference_source_guard import capture

REPO = Path(__file__).resolve().parents[1]
ROOTS = ('tools/prepare_authored_record_clear.py', 'tools/prepare_authored_exmem_stage.py',
         'tools/prepare_authored_cpu_banks.py', 'tools/native_arm_admission.py')
SNAPSHOT = capture(REPO, ROOTS)
from prepare_authored_exmem_stage import fixture as parent_fixture, branch, BASE
from prepare_authored_cpu_banks import prepare
from native_arm_admission import metadata


def jump(pc, target, condition=14):
    return (condition << 28) | 0x0a000000 | ((target-pc-8)//4 & 0xffffff)


def fixture():
    image, entries, blocks = parent_fixture()
    added = [
        ('clear_call', 768, [branch(768, 800)]),
        ('clear_veneer', 800, [0xe59fc0d4, 0xe3a02000, 0xe12fff1c]),
        # Finder stops at conditional block return. Preserve its false path as
        # an explicitly sized adjacent authored entry, not assumed owned bytes.
        ('clear_body', 832, [0xe92d41f0, 0xe1d840b0, 0xe1500004, 0x18bd81f0]),
        ('clear_success', 848, [0xe3520000, jump(852, 0x2000, 1), branch(856, 932),
                           0xe3590000, jump(864, 0x2200, 1), 0xe3a05000,
                           0xe5885000, 0xe1c850b4, 0xe3520000,
                           jump(884, 0x2400, 1), branch(888, 952),
                           0xe3a00000, 0xe8bd81f0]),
        ('clear_mask_a', 932, [0xe10f6000, 0xe38670c0, 0xe121f007, 0xe1a00000, 0xe12fff1e]),
        ('clear_mask_b', 952, [0xe10f6000, 0xe38670c0, 0xe1a07007, 0xe121f007, 0xe1a00000, 0xe12fff1e]),
    ]
    for name, offset, words in added:
        struct.pack_into('<%dI' % len(words), image, offset, *words)
        entries.append((name, BASE+offset, 'arm', 4*len(words)))
    struct.pack_into('<I', image, 772, 0xe7f000f0)  # Non-dispatched return stop.
    struct.pack_into('<I', image, 1020, BASE+832)   # Authored immutable input literal.
    return image, entries, blocks+added


def main(source, out):
    if capture(REPO, ROOTS) != SNAPSHOT:
        raise ValueError('authored continuation source closure changed')
    image, entries, blocks = fixture()
    prepare(source, out, (image, entries), Path(__file__))
    manifest = out/'record-clear-manifest.json'
    if manifest.exists():
        saved = json.loads(manifest.read_text(encoding='utf-8'))
        if saved['sources'] != SNAPSHOT or any(hashlib.sha256((out/n).read_bytes()).hexdigest() != h for n, h in saved['files'].items()):
            raise ValueError('fresh authored continuation output required')
        return
    kinds = {'data':'DATA', 'call':'CALL', 'return':'RETURN', 'tail':'TAIL',
             'branch':'BRANCH', 'load':'LOAD', 'store':'STORE', 'save_block':'SAVE_BLOCK',
             'load_block':'LOAD_BLOCK', 'mrs':'MRS', 'msr':'MSR'}
    records = []
    for _, offset, words in blocks:
        for i, word in enumerate(words):
            m = metadata(word)
            records.append('{%du,0x%08xu,%du,%du,%du,IVNA_%s,%du,%du,0},' %
                           (offset+4*i, word, m['reads'], m['writes'], m['flags_required'],
                            kinds[m['kind']], m['register_list'], offset))
    records += ['{160,0xdf03,0xe001,0,0,IVNA_SERVICE,0,160,1},',
                '{162,0x4770,0x6000,0,0,IVNA_RETURN,0,160,1},']
    for offset in (4, 20, 772):
        word = 0xe7f000f0 if offset == 772 else 0xe1a00000
        records.append('{%d,0x%08x,0,0,0,IVNA_DATA,0,%d,0},' % (offset, word, offset))
    bank = hashlib.sha256(image).hexdigest()
    site = hashlib.sha256(image[160:164]).hexdigest()
    files = {}
    def save(name, text):
        (out/name).write_text(text, encoding='utf-8')
        files[name] = hashlib.sha256((out/name).read_bytes()).hexdigest()
    save('exmem_stage_metadata.inc', '\n'.join(records)+'\n')
    save('exmem_stage_identity.h', '#define STAGE_BANK_SHA256 "%s"\n#define STAGE_SITE_SHA256 "%s"\n' % (bank, site))
    for cpu in (0, 1):
        save('stage%d_identity.c' % cpu, '#include "runtime_arm.h"\nunsigned stage%d_static(void){return NDS_STATIC_CPU;}\nconst char* stage%d_bank_sha256(void){return "%s";}\nconst char* stage%d_site_sha256(void){return "%s";}\n' % (cpu, cpu, bank, cpu, site))
    manifest.write_text(json.dumps({'authored_only': True, 'sources': SNAPSHOT, 'files': files,
                                   'bank_sha256': bank, 'site_sha256': site}, indent=2)+'\n', encoding='utf-8')
    if capture(REPO, ROOTS) != SNAPSHOT:
        raise ValueError('authored continuation sources changed during generation')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--source-closure', action='store_true')
    args = parser.parse_args()
    if args.source_closure:
        if args.source or args.out: parser.error('source-closure takes no paths')
        print(json.dumps({'sha256': hashlib.sha256(json.dumps(SNAPSHOT, sort_keys=True).encode()).hexdigest(),
                          'files': list(SNAPSHOT['sources'])}))
    else:
        if not args.source or not args.out: parser.error('source and out required')
        main(args.source.resolve(), args.out.resolve())
