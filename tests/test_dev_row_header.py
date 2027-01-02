"""The header for the game's single instructions: only the named helpers change, only the single instructions use it,
and a different upstream header stops the build."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import export_build_plan  # noqa: E402
import prepare_dev_row_header as rows  # noqa: E402

UPSTREAM = os.environ.get('IVALICE_UPSTREAM_SOURCE_DIR')


class Staging(unittest.TestCase):
    def authored_header(self):
        kinds = ('NDS_MACHINERY_INLINE', 'NDS_HOT_INLINE', 'static inline')
        lines = ['#pragma once', 'static inline int arm_other(int a) { return bus_read_u32(a); }']
        for number, name in enumerate(rows.SHARED_HELPERS):
            lines.append('%s uint32_t %s(uint32_t a) { return a; }' % (kinds[number % 3], name))
        return '\n'.join(lines) + '\n'

    def test_only_the_shared_helpers_change(self):
        before = self.authored_header().splitlines()
        after = rows.call_helpers(self.authored_header()).splitlines()
        self.assertEqual(after[:2], before[:2])
        for old, new in zip(before[2:], after[2:]):
            self.assertEqual(new, rows.CALLED + ' ' + old[old.index('uint32_t'):])

    def test_a_missing_helper_stops_the_build(self):
        with self.assertRaisesRegex(ValueError, 'runtime_tick'):
            rows.call_helpers(self.authored_header().replace('runtime_tick', 'renamed'))

    def test_another_upstream_header_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / rows.SOURCE
            source.parent.mkdir(parents=True)
            source.write_text(self.authored_header())
            with self.assertRaisesRegex(ValueError, 'pinned runtime header differs'):
                rows.prepare(Path(folder), Path(folder) / 'build')
            self.assertFalse((Path(folder) / 'build').exists())

    @unittest.skipUnless(UPSTREAM, 'needs the pinned upstream source')
    def test_pinned_header_is_staged_once_and_kept(self):
        with tempfile.TemporaryDirectory() as folder:
            rows.prepare(Path(UPSTREAM), Path(folder))
            staged = Path(folder) / rows.STAGED
            self.assertEqual(staged.read_text(encoding='utf-8').count(rows.CALLED), len(rows.SHARED_HELPERS))
            os.utime(staged, (1, 1))
            rows.prepare(Path(UPSTREAM), Path(folder))
            self.assertEqual(staged.stat().st_mtime, 1)


class Plan(unittest.TestCase):
    def test_the_checked_in_plan_compiles_single_instructions_the_light_way(self):
        plan = json.loads((ROOT / 'release' / 'build-plan-966.json').read_text(encoding='utf-8'))
        self.assertEqual(plan, export_build_plan.light_rows(json.loads(json.dumps(plan))))

    def test_only_single_instructions_are_compiled_the_light_way(self):
        plan = json.loads((ROOT / 'release' / 'build-plan-966.json').read_text(encoding='utf-8'))
        light = export_build_plan.light_rows(json.loads(json.dumps(plan)))
        self.assertEqual(export_build_plan.light_rows(json.loads(json.dumps(light))), light)
        for job in light['compile']:
            name = job['src'].rsplit('/', 1)[-1]
            is_row = (name.startswith(('copy_', 'wram_', 'authored_')) and '{package}' in job['src']
                      and not name.endswith(('_dispatch.c', '_identity.c')))
            self.assertEqual('{build}/dev-row-source' in job['argv'], is_row, name)
            if not is_row:
                self.assertNotIn('-O1', job['argv'], name)
        self.assertIn(['tools/prepare_dev_row_header.py', '{upstream}', '{build}'], light['stage'])


if __name__ == '__main__':
    unittest.main()
