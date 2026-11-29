# SPDX-License-Identifier: GPL-3.0-or-later
"""Authored build inputs for the staged melonDS software 3D renderer. No external checkout required."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_dev_soft3d_source as soft3d


class Soft3dSourceTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.upstream = Path(work.name) / 'upstream'
        self.build = Path(work.name) / 'build'
        self.source = self.upstream / soft3d.SOURCE
        self.output = self.build / soft3d.STAGED
        self.source.parent.mkdir(parents=True)
        self.original = b'int bands = 1;\n'
        self.adjusted = b'int bands = 2;\n'
        self.source.write_bytes(self.original)
        pins = patch.multiple(soft3d, SOURCE_LF_SHA256=soft3d.sha256(self.original),
                              COMPILED_SHA256=soft3d.sha256(self.adjusted),
                              SOFT3D_EDITS=((b'= 1;', b'= 2;'),))
        pins.start()
        self.addCleanup(pins.stop)

    def test_both_line_endings_produce_identical_stable_output(self):
        for newline in (b'\r\n', b'\n'):
            with self.subTest(newline=newline):
                original = self.original.replace(b'\n', newline)
                self.source.write_bytes(original)
                soft3d.prepare(self.upstream, self.build)
                self.assertEqual(self.source.read_bytes(), original)
                self.assertEqual(self.output.read_bytes(), self.adjusted)
                identity = soft3d.soft3d_identity(self.upstream, self.build)
                self.assertEqual(identity['source_sha256'], soft3d.sha256(original))
                self.assertEqual(identity['source_lf_sha256'], soft3d.sha256(self.original))
                self.assertEqual(identity['compiled_sha256'], soft3d.sha256(self.adjusted))
                with patch.object(Path, 'replace', side_effect=AssertionError('rewrote identical source')):
                    soft3d.prepare(self.upstream, self.build)

    def test_changed_input_or_generated_source_refuses_identity(self):
        soft3d.prepare(self.upstream, self.build)
        self.output.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'compiled software 3D renderer source differs'):
            soft3d.soft3d_identity(self.upstream, self.build)
        soft3d.prepare(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)
        self.source.write_bytes(b'changed')
        for check in (soft3d.prepare, soft3d.soft3d_identity):
            with self.assertRaisesRegex(ValueError, 'pinned melonDS software 3D renderer source differs'):
                check(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)

    def test_unreviewed_transform_cannot_replace_generated_source(self):
        with patch.object(soft3d, 'SOFT3D_EDITS', ((b'= 1;', b'= 3;'),)):
            with self.assertRaisesRegex(ValueError, 'adjusted software 3D renderer source differs'):
                soft3d.prepare(self.upstream, self.build)
        self.assertFalse(self.output.exists())

    def test_generated_directory_cannot_override_melonds_headers(self):
        soft3d.prepare(self.upstream, self.build)
        (self.output.parent / 'GPU3D_Soft.h').write_text('/* authored shadow */')
        for check in (soft3d.prepare, soft3d.soft3d_identity):
            with self.assertRaisesRegex(ValueError, 'shadows a melonDS header'):
                check(self.upstream, self.build)


class ReviewedSoft3dEditTests(unittest.TestCase):
    """The reviewed edits against an authored stand-in with the same edit locations."""
    def test_edits_apply_once_each_and_keep_the_serial_path(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        upstream = Path(work.name) / 'upstream'
        source = upstream / soft3d.SOURCE
        source.parent.mkdir(parents=True)
        authored = b''.join(old + b'/* authored filler */\n' for old, _ in soft3d.SOFT3D_EDITS)
        source.write_bytes(authored)
        with patch.object(soft3d, 'SOFT3D_EDITS', soft3d.SOFT3D_EDITS), \
                patch.object(soft3d, 'SOURCE_LF_SHA256', soft3d.sha256(authored)):
            adjusted = soft3d.adjusted(upstream)
            for old, new in soft3d.SOFT3D_EDITS:
                self.assertEqual(adjusted.count(new), 1)
                # Every edit only adds lines: each original line is still there, in order.
                position = 0
                for line in old.splitlines(keepends=True):
                    position = new.index(line, position) + len(line)
            # The banded path is taken only for the threaded renderer with the switch set; the
            # original serial loop follows unchanged.
            self.assertIn(b'if (threaded && IvBandCount() > 1 && IvBanded::Render(*this, gpu, polygons, npolys))', adjusted)
            self.assertIn(b'if (!value || !*value || !strcmp(value, "1"))\n            return 1;', adjusted)
            source.write_bytes(authored + soft3d.SOFT3D_EDITS[0][0])
            with patch.object(soft3d, 'SOURCE_LF_SHA256', soft3d.sha256(authored + soft3d.SOFT3D_EDITS[0][0])):
                with self.assertRaisesRegex(ValueError, 'expected one pinned software 3D renderer edit location'):
                    soft3d.adjusted(upstream)


if __name__ == '__main__':
    unittest.main()
