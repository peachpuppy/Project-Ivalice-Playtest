"""Export a playtester recipe from a verified private package pair (owner only).

usage: export_tester_recipe.py --pre PRE_PACKAGE --package PACKAGE --rom ROM --ndsrecomp PATH
                               --private-root PRIVATE_DIR --home HOME_DIR --out release/recipe-NNN
                               --stitch-counts NAME [...] --stitch-option OPT [...]

PRE_PACKAGE is the package the region stitcher ran on; PACKAGE is its stitched
result. Every PRE_PACKAGE file is classified (tools/tester_recipe.py): ROM slice,
computed card data, C rendering, translator output, or stored text. The stored
text is path-scrubbed and must contain no byte arrays and no private paths, or
the export stops. Translator outputs are regenerated here to record their exact
post-processing. Run tools/build_from_rom.py --no-build afterwards for the full check.

--base-recipe OLD (a package that only *adds* banks to OLD's): every bank file of OLD must be
in the new package byte for byte, or the export stops; those banks keep OLD's entries and
only the new banks go through the translator. The changes against OLD are printed.

The export also stops if a function has its address stored in the game's data but is not
compiled (tools/audit_stored_address_roots.py); --allow-stored-gaps names an accepted image.
"""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tester_recipe as R  # noqa: E402
from build_from_rom import restrict_dispatch, low_priority  # noqa: E402
import split_cpu0_body as S  # noqa: E402
import audit_stored_address_roots as A  # noqa: E402

BANK_CONFIG = re.compile(r'^(?:cpu([01])|((?:copy|wram)_cpu[01]_\d+))\.toml$')


def classify(pre, rom, header, values):
    names = sorted(p.name for p in pre.iterdir() if p.is_file() and not R.EXCLUDED.match(p.name))
    data = {n: (pre / n).read_bytes() for n in names}
    files, banks, stored = {}, [], {}
    claimed = set()
    for name in names:
        m = BANK_CONFIG.match(name)
        if not m:
            continue
        bank = 'authored_cpu' + m[1] if m[1] else m[2]
        binary = 'image%s.bin' % m[1] if m[1] else m[2] + '.bin'
        outputs = [bank + s for s in ('.c', '.h', '_dispatch.c')]
        if not all(o in data for o in outputs) or binary not in data:
            raise SystemExit('bank %s lacks its outputs or binary' % bank)
        banks.append({'bank': bank, 'config': name, 'bin': binary, 'files': {o: {} for o in outputs}})
        claimed.update(outputs)
    for name in names:
        if name in claimed:
            continue
        blob = data[name]
        if name.endswith('.bin'):
            if name == 'card_boot.bin':
                if R.card_boot(header, R.ROM_SIZE) != blob:
                    raise SystemExit('card_boot.bin is not the computed card data')
                files[name] = {'kind': 'card_boot', 'sha256': R.sha256(blob)}
                continue
            offset = rom.find(blob)
            if offset < 0:
                raise SystemExit('cannot locate %s in the ROM' % name)
            files[name] = {'kind': 'rom', 'offset': offset, 'length': len(blob), 'sha256': R.sha256(blob)}
            continue
        if name.endswith('.inc') and (name[:-4] + '.bin') in data:
            source = name[:-4] + '.bin'
            for style in ('rows32', 'spaced', 'compact'):
                rendered = R.render_inc(name[:-4], data[source], style)
                for newline in ('lf', 'crlf'):
                    if R.apply_newlines(rendered, newline) == blob:
                        files[name] = {'kind': 'render', 'source': source, 'array': name[:-4], 'style': style,
                                       'newline': newline, 'sha256': R.sha256(blob)}
                        break
                if name in files:
                    break
            if name not in files:
                raise SystemExit('%s is not a known rendering of %s' % (name, source))
            continue
        template = R.scrub(blob, values)
        R.check_publishable(name, template)
        stored[name] = template
        entry = {'kind': 'text', 'sha256': R.sha256(blob)}
        if template != blob:
            entry['template_sha256'] = R.sha256(template)
        files[name] = entry
    return data, files, banks, stored


def record_translation(translator, data, bank, work):
    folder = Path(tempfile.mkdtemp(prefix='ex-', dir=work))
    try:
        (folder / 'bank.toml').write_bytes(data[bank['config']])
        (folder / 'bank.bin').write_bytes(data[bank['bin']])
        out = folder / 'out'
        out.mkdir()
        subprocess.run([str(translator), '--config', str(folder / 'bank.toml'), '--bin', str(folder / 'bank.bin'),
                        '--out', str(out), '--bank', bank['bank'], *R.TRANSLATOR_FLAGS], capture_output=True,
                       timeout=600, check=True, env=dict(os.environ, **R.TRANSLATOR_ENV), **low_priority())
        entries = R.toml_entries(data[bank['config']].decode('utf-8'))
        for name in bank['files']:
            raw = (out / name).read_bytes().replace(b'\r\n', b'\n')
            want = data[name]
            for restrict in (False, True):
                candidate = raw
                if restrict:
                    if not name.endswith('_dispatch.c'):
                        continue
                    candidate = restrict_dispatch(raw.decode('utf-8'), bank['bank'], entries)[0].encode('utf-8')
                for newline in ('lf', 'crlf'):
                    if R.apply_newlines(candidate, newline) == want:
                        bank['files'][name] = {'restrict': restrict, 'newline': newline}
                        break
                if bank['files'][name]:
                    break
            if not bank['files'][name]:
                # A later project tool edited this output (e.g. address-only mapped stubs).
                base = raw
                restrict = False
                if name.endswith('_dispatch.c'):
                    try:
                        base = restrict_dispatch(raw.decode('utf-8'), bank['bank'], entries)[0].encode('utf-8')
                        restrict = True
                    except ValueError:
                        base = raw
                plain = want.replace(b'\r\n', b'\n')
                edits = R.reference_lines(base, R.make_line_patch(base, plain))
                R.check_publishable(name + ' patch', R.patch_text(edits))
                if R.apply_line_patch(base, edits) != plain:
                    raise RuntimeError('%s line patch does not apply' % name)
                bank['files'][name] = {'restrict': restrict, 'newline': R.newline_style(want), 'patch': name + '.patch.json'}
                bank.setdefault('_patches', {})[name + '.patch.json'] = json.dumps(edits, separators=(',', ':')).encode('ascii')
        return bank
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def load_base(recipe):
    manifest = R.load_manifest(recipe)
    archive = (Path(recipe) / manifest['archive']).read_bytes()
    if R.sha256(archive) != manifest['archive_sha256']:
        raise SystemExit('base recipe archive differs from its manifest')
    return manifest, R.read_tar(archive)


def reuse_base(base, data, files, banks, stored):
    """Keep the base recipe's entries for unchanged files. -> banks that still need the translator.

    Stops unless every base bank is present with identical configuration, image and output bytes."""
    manifest, texts = base
    old = manifest['files']
    present = {bank['bank'] for bank in banks}
    for bank in manifest['banks']:
        if bank['bank'] not in present:
            raise SystemExit('base bank %s is missing' % bank['bank'])
        for name in [bank['config'], bank['bin'], *bank['files']]:
            if R.sha256(data[name]) != old[name]['sha256']:
                raise SystemExit('base bank file changed: ' + name)
        for name, rule in bank['files'].items():
            if rule.get('patch'):
                stored[rule['patch']] = texts[rule['patch']]
    for name, entry in old.items():
        if name not in data:
            raise SystemExit('base file is missing: ' + name)
        if name not in files:
            continue  # translator output, checked above
        new = files[name]
        # Text with local paths is compared by its path-free template, not by this PC's spelling.
        if new.get('template_sha256', new['sha256']) == entry.get('template_sha256', entry['sha256']):
            files[name] = entry
    done = {bank['bank'] for bank in manifest['banks']}
    return [bank for bank in banks if bank['bank'] not in done]


def base_changes(base, manifest):
    """Printed summary of a derived recipe: names only."""
    lines = []
    for part in ('files', 'stitched'):
        old, new = base[part], manifest[part]

        def key(entry):
            return {k: v for k, v in entry.items() if k != 'sha256' or 'template_sha256' not in entry}
        lines.append('%s: %d unchanged' % (part, sum(1 for n in old if n in new and key(old[n]) == key(new[n]))))
        lines += ['  added   ' + n for n in new if n not in old]
        lines += ['  removed ' + n for n in old if n not in new]
        lines += ['  changed ' + n for n in old if n in new and key(old[n]) != key(new[n])]
    lines.append('split parts identical: %s' % (base.get('split') == manifest.get('split')))
    return lines


def split_section(body, count):
    """Recipe entry for tools/split_cpu0_body.py: part count and each part's sha256 (no game bytes)."""
    parts = S.split(body.read_bytes(), count)
    return {'bank': S.BANK, 'parts': count,
            'files': {name: {'sha256': R.sha256(part)} for name, part in zip(S.part_names(count), parts)}}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('--pre', '--package', '--rom', '--ndsrecomp', '--private-root', '--home', '--out'):
        ap.add_argument(name, type=Path, required=True)
    ap.add_argument('--stitch-counts', action='append', required=True)
    ap.add_argument('--stitch-option', action='append', default=[])
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--cpu0-parts', type=int, default=0,
                    help='record that build_from_rom.py splits authored_cpu0.c into this many parts (0 = no split)')
    ap.add_argument('--base-recipe', type=Path, help='existing recipe this package only adds banks to')
    ap.add_argument('--allow-stored-gaps', action='append', default=[], metavar='IMAGE',
                    help='image whose uncompiled stored addresses are known and accepted, e.g. overlay13')
    a = ap.parse_args(argv)
    pre, final = a.pre.resolve(), a.package.resolve()
    header = R.verify_rom(a.rom)
    rom = a.rom.read_bytes()
    values = {'@IVALICE_PRIVATE@': a.private_root.resolve(), '@IVALICE_NDSRECOMP@': a.ndsrecomp.resolve(),
              '@IVALICE_HOME@': a.home.resolve()}
    gaps = A.open_gaps(A.report(pre, a.rom), a.allow_stored_gaps)
    if gaps:
        raise SystemExit('functions named in stored data but not compiled: '
                         + ', '.join('%s %s' % (g['image'], g['address']) for g in gaps))
    data, files, banks, stored = classify(pre, rom, header, values)
    base = load_base(a.base_recipe) if a.base_recipe else None
    todo = reuse_base(base, data, files, banks, stored) if base else banks
    translator = a.ndsrecomp / 'recompiler' / 'build-ivalice' / ('nds_recompile.exe' if os.name == 'nt' else 'nds_recompile')
    work = Path(tempfile.mkdtemp(prefix='ivalice-export-'))
    try:
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
            banks = list(pool.map(lambda b: record_translation(translator, data, b, work), todo))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for bank in banks:
        for patch_name, patch in bank.pop('_patches', {}).items():
            stored[patch_name] = patch
        for name in bank['files']:
            files[name] = {'kind': 'translate', 'bank': bank['bank'], 'sha256': R.sha256(data[name])}
    if base:
        files.update({n: e for n, e in base[0]['files'].items() if e['kind'] == 'translate'})
        banks += base[0]['banks']
    stitched = {}
    for p in sorted(final.iterdir()):
        if not p.is_file() or R.EXCLUDED.match(p.name) or S.PART.fullmatch(p.name):
            continue  # split parts are made after stitching and recorded under 'split'
        blob = p.read_bytes()
        if p.name in data and data[p.name] == blob:
            continue
        template = R.scrub(blob, values)
        entry = {'sha256': R.sha256(blob)}
        if p.name.endswith('.json'):
            entry['metadata'] = True  # read by tools, never compiled
        if template != blob:
            R.check_publishable(p.name, template)
            entry['template_sha256'] = R.sha256(template)
        old = base[0]['stitched'].get(p.name) if base else None
        if old and old.get('template_sha256', old['sha256']) == entry.get('template_sha256', entry['sha256']):
            entry = old
        stitched[p.name] = entry
    for name in a.stitch_counts:
        if name not in stored:
            raise SystemExit('stitch counts file %s is not stored in the recipe' % name)
    out = a.out
    out.mkdir(parents=True, exist_ok=True)
    archive = R.deterministic_tar(stored)
    (out / 'recipe-files.tar.xz').write_bytes(archive)
    manifest = {'format': 'ivalice-tester-recipe-1', 'rom_sha256': R.ROM_SHA256, 'rom_size': R.ROM_SIZE,
                'ndsrecomp_commit': R.NDSRECOMP_COMMIT, 'pre_package': pre.name, 'package': final.name,
                'archive': 'recipe-files.tar.xz', 'archive_sha256': R.sha256(archive),
                'stitch': {'counts': a.stitch_counts, 'options': a.stitch_option},
                'files': dict(sorted(files.items())), 'banks': sorted(banks, key=lambda b: b['bank']),
                'stitched': stitched}
    if a.cpu0_parts:
        manifest['split'] = split_section(final / S.BODY, a.cpu0_parts)
    text = json.dumps(manifest, indent=1, sort_keys=False).encode('utf-8') + b'\n'
    R.check_publishable('manifest.json', text)
    (out / 'manifest.json').write_bytes(text)
    if base:
        print('\n'.join(base_changes(base[0], manifest)))
    kinds = {}
    for entry in files.values():
        kinds[entry['kind']] = kinds.get(entry['kind'], 0) + 1
    print('recipe written:', out, 'files', len(files), kinds, 'stitched', len(stitched),
          'archive %.1f MB' % (len(archive) / 2 ** 20))


if __name__ == '__main__':
    main()
