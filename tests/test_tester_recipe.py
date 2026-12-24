"""Playtester recipe rules (tools/tester_recipe.py): authored data only, no ROM."""
import json
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import tester_recipe as R  # noqa: E402
import export_tester_recipe as E  # noqa: E402


class RecipeRules(unittest.TestCase):
    def test_render_styles(self):
        data = bytes(range(40))
        rows = R.render_inc('image0', data, 'rows32').decode()
        self.assertTrue(rows.startswith('static const unsigned char image0[]={\n0,1,'))
        self.assertEqual(rows.count('\n'), 4)
        self.assertEqual(R.render_inc('h', b'\x01\x02', 'spaced'), b'static const unsigned char h[] = {1,2};\n')
        self.assertEqual(R.render_inc('c', b'\x01\x02', 'compact'), b'static const unsigned char c[]={1,2};\n')
        with self.assertRaises(ValueError):
            R.render_inc('x', b'', 'other')

    def test_newlines(self):
        self.assertEqual(R.apply_newlines(b'a\nb\n', 'crlf'), b'a\r\nb\r\n')
        self.assertEqual(R.apply_newlines(b'a\r\nb\r\n', 'lf'), b'a\nb\n')
        self.assertEqual(R.newline_style(b'a\r\nb\r\n'), 'crlf')
        self.assertEqual(R.newline_style(b'a\nb'), 'lf')
        with self.assertRaises(ValueError):
            R.newline_style(b'a\r\nb\n')

    def test_card_boot_matches_header_rule(self):
        header = bytearray(0x200)
        header[0x14] = 10                     # 128 MiB capacity
        header[0x15e:0x160] = b'\x34\x12'
        header[0x6c:0x6e] = b'\x78\x56'
        boot = R.card_boot(bytes(header), 128 << 20)
        chip = 0xc2 | (127 << 8)
        self.assertEqual(boot, struct.pack('<IIHH', chip, chip, 0x1234, 0x5678) + b'\x01\x00')
        with self.assertRaises(ValueError):
            R.card_boot(bytes(header), (128 << 20) + 1)

    def test_scrub_round_trip_all_spellings(self):
        values = {'@IVALICE_PRIVATE@': 'D:\\Owner\\Private', '@IVALICE_HOME@': 'D:\\Owner'}
        text = (b'{"a": "D:\\\\Owner\\\\Private\\\\ROMs\\\\x.nds", "b": "D:/Owner/Private/DevBoot",'
                b' "c": "D:\\\\Owner\\\\notes"}')
        scrubbed = R.scrub(text, values)
        self.assertNotIn(b'Owner', scrubbed)
        self.assertIn(b'@IVALICE_PRIVATE_JSON@', scrubbed)
        self.assertIn(b'@IVALICE_PRIVATE_POSIX@', scrubbed)
        self.assertEqual(R.unscrub(scrubbed, values), text)
        other = {'@IVALICE_PRIVATE@': '/srv/t', '@IVALICE_HOME@': '/srv/t/home'}
        self.assertIn(b'/srv/t/DevBoot', R.unscrub(scrubbed, other))

    def test_template_match_on_posix_paths(self):
        # Windows template: a C file with the POSIX token, a JSON file with the JSON token. On Linux the
        # three spellings of /srv/t are one text, so the token form is found by the exact hash.
        c_template = b'const char* p="@IVALICE_PRIVATE_POSIX@/DevBoot";'
        json_template = b'{"r": "@IVALICE_PRIVATE_JSON@/ROMs/x.nds", "n": "@IVALICE_NDSRECOMP_JSON@"}'
        linux = {'@IVALICE_PRIVATE@': '/srv/t', '@IVALICE_NDSRECOMP@': '/opt/nr', '@IVALICE_HOME@': '/srv/t/home'}
        for template in (c_template, json_template):
            data = R.unscrub(template, linux)
            self.assertNotIn(b'@IVALICE', data)
            self.assertTrue(R.template_matches(data, linux, R.sha256(template)))
            self.assertFalse(R.template_matches(data + b' ', linux, R.sha256(template)))
        windows = {'@IVALICE_PRIVATE@': 'D:\\Owner\\Private'}
        data = R.unscrub(c_template, windows)
        self.assertTrue(R.template_matches(data, windows, R.sha256(c_template)))
        self.assertFalse(R.template_matches(data, windows, R.sha256(json_template)))

    def test_publishable_rejects_bytes_and_paths(self):
        R.check_publishable('ok.toml', b'[[entry_point]]\naddr=33670580\nmode="thumb"\n')
        with self.assertRaises(ValueError):
            R.check_publishable('x.c', b'static const uint8_t v[] = {\n 0x01u,0xC3u,0xA0u,0xE3u,0x08u,0xC2u,0x8Cu,0xE5u,\n};')
        with self.assertRaises(ValueError):
            R.check_publishable('x.inc', b'static const unsigned char i[]={' + b','.join(b'%d' % n for n in range(30)) + b'};')
        with self.assertRaises(ValueError):
            R.check_publishable('row.c', b'static const uint8_t v[] = {\n    0x06u,0x00u,\n};')
        with self.assertRaises(ValueError):
            R.check_publishable('p.json', b'{"source": "C:\\\\Users\\\\someone\\\\rom.nds"}')
        with self.assertRaises(ValueError):
            R.check_publishable('p.json', b'{"source": "/home/someone/rom.nds"}')

    def test_toml_entries(self):
        config = '[program]\r\nid="b"\r\n[[entry_point]]\r\naddr=16\r\nmode="arm"\r\nsize=4\r\n[[entry_point]]\naddr=21\nmode="thumb"\n'
        self.assertEqual(R.toml_entries(config), {(16, 'arm'), (21, 'thumb')})
        with self.assertRaises(ValueError):
            R.toml_entries('[[entry_point]]\naddr=1\n')

    def test_line_patch_stores_only_added_lines(self):
        raw = b'one\ntwo\nthree\nfour'
        want = b'one\nthree\nstub a\nstub b\nfour'
        edits = R.make_line_patch(raw, want)
        stored = json.dumps(edits)
        self.assertNotIn('two', stored)
        self.assertNotIn('three', stored)
        self.assertEqual(R.apply_line_patch(raw, edits), want)

    def test_line_references_copy_no_text(self):
        raw = b'0x06u,0x00u,\nkeep\n0x83u,0xE9u,'
        want = b'0x83u,0xE9u,\nkeep\n0x06u,0x00u,\nnew stub'
        edits = R.reference_lines(raw, R.make_line_patch(raw, want))
        self.assertNotIn(b'0x', R.patch_text(edits))
        self.assertIn(b'new stub', R.patch_text(edits))
        self.assertEqual(R.apply_line_patch(raw, edits), want)

    def test_deterministic_archive(self):
        files = {'b.toml': b'x', 'a.txt': b'y' * 100}
        first, second = R.deterministic_tar(files), R.deterministic_tar(dict(reversed(list(files.items()))))
        self.assertEqual(first, second)
        self.assertEqual(R.read_tar(first), files)

    def test_exclusions(self):
        for name in ('rowcounts-s2a-walk.txt', 'gx18-trace-nat.bin', 'cmp-offline-summary.json',
                     'player-save-native-build-81.json', 'observed-overlay-root.json', 'table-overlay-roots.json', 'blocks_cpu0_rows.c'):
            self.assertTrue(R.EXCLUDED.match(name), name)
        for name in ('rowcounts-c952-walk.txt', 'copy_cpu0_1.toml', 'regions_cpu0_rows.c', 'preparation.json'):
            self.assertFalse(R.EXCLUDED.match(name), name)


class DerivedRecipe(unittest.TestCase):
    """export_tester_recipe.py --base-recipe: old banks must be the same bytes; only new ones are translated."""

    def setUp(self):
        self.data = {'a.toml': b't', 'a.bin': b'b', 'a.c': b'c', 'p.inc': b'one', 'n.toml': b'n', 'n.bin': b'b', 'n.c': b'd'}
        sha = lambda name: R.sha256(self.data[name])
        old_bank = {'bank': 'a', 'config': 'a.toml', 'bin': 'a.bin', 'files': {'a.c': {'restrict': True, 'newline': 'lf', 'patch': 'a.c.patch.json'}}}
        self.base = ({'files': {'a.toml': {'kind': 'text', 'sha256': sha('a.toml')}, 'a.bin': {'kind': 'rom', 'offset': 4, 'sha256': sha('a.bin')},
                                'a.c': {'kind': 'translate', 'bank': 'a', 'sha256': sha('a.c')},
                                'p.inc': {'kind': 'text', 'sha256': 'other PC', 'template_sha256': 'T'}},
                      'banks': [old_bank]}, {'a.c.patch.json': b'[]'})
        self.files = {'a.toml': {'kind': 'text', 'sha256': sha('a.toml')}, 'a.bin': {'kind': 'rom', 'offset': 9, 'sha256': sha('a.bin')},
                      'p.inc': {'kind': 'text', 'sha256': 'this PC', 'template_sha256': 'T'}, 'n.toml': {'kind': 'text', 'sha256': sha('n.toml')}}
        self.banks = [{'bank': n, 'config': n + '.toml', 'bin': n + '.bin', 'files': {n + '.c': {}}} for n in 'an']

    def test_only_new_banks_are_left(self):
        stored = {}
        todo = E.reuse_base(self.base, self.data, self.files, self.banks, stored)
        self.assertEqual([b['bank'] for b in todo], ['n'])
        self.assertEqual(stored, {'a.c.patch.json': b'[]'})
        self.assertEqual(self.files['a.bin']['offset'], 4)
        self.assertEqual(self.files['p.inc']['sha256'], 'other PC')

    def test_a_changed_or_missing_base_file_stops(self):
        for name in ('a.toml', 'a.bin', 'a.c'):
            with self.assertRaises(SystemExit):
                E.reuse_base(self.base, dict(self.data, **{name: b'x'}), dict(self.files), self.banks, {})
        with self.assertRaises(SystemExit):
            E.reuse_base(self.base, self.data, self.files, self.banks[1:], {})
        with self.assertRaises(SystemExit):
            E.reuse_base(self.base, {k: v for k, v in self.data.items() if k != 'p.inc'}, self.files, self.banks, {})


class PublishedRecipe(unittest.TestCase):
    """If a recipe is checked in, it must pass the same rules (no ROM needed)."""

    def test_checked_in_recipes(self):
        root = Path(__file__).resolve().parent.parent / 'release'
        recipes = sorted(root.glob('recipe-*/manifest.json')) if root.is_dir() else []
        for manifest_path in recipes:
            manifest = R.load_manifest(manifest_path.parent)
            archive = (manifest_path.parent / manifest['archive']).read_bytes()
            self.assertEqual(R.sha256(archive), manifest['archive_sha256'])
            R.check_publishable(str(manifest_path), manifest_path.read_bytes())
            stored = R.read_tar(archive)
            patches = {rule['patch'] for bank in manifest['banks'] for rule in bank['files'].values() if rule.get('patch')}
            for name, data in stored.items():
                if name in patches:
                    R.check_publishable(name, R.patch_text(json.loads(data)))
                    continue
                R.check_publishable(name, data)
                self.assertEqual(manifest['files'][name]['kind'], 'text')
            for name, entry in manifest['files'].items():
                self.assertIn(entry['kind'], ('rom', 'card_boot', 'render', 'translate', 'text'))
                if entry['kind'] == 'text':
                    self.assertIn(name, stored)


if __name__ == '__main__':
    unittest.main()
