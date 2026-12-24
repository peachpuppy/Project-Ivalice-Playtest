# SPDX-License-Identifier: GPL-3.0-or-later
"""Authored build inputs for the staged melonDS software 3D device. No external checkout required."""
from pathlib import Path
import re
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
        self.geometry = self.upstream / soft3d.GEOMETRY_SOURCE
        self.geometry_output = self.build / soft3d.GEOMETRY_STAGED
        self.geometry.write_bytes(b'int x = 3;\n')
        self.header_output = self.build / soft3d.HEADER_STAGED
        (self.upstream / soft3d.HEADER_SOURCE).write_bytes(b'int width = 5;\n')
        pins = patch.multiple(soft3d, SOURCE_LF_SHA256=soft3d.sha256(self.original),
                              COMPILED_SHA256=soft3d.sha256(self.adjusted),
                              SOFT3D_EDITS=((b'= 1;', b'= 2;'),),
                              GEOMETRY_LF_SHA256=soft3d.sha256(b'int x = 3;\n'),
                              GEOMETRY_COMPILED_SHA256=soft3d.sha256(b'int x = 4;\n'),
                              GEOMETRY_EDITS=((b'= 3;', b'= 4;'),),
                              HEADER_LF_SHA256=soft3d.sha256(b'int width = 5;\n'),
                              HEADER_COMPILED_SHA256=soft3d.sha256(b'int width = 6;\n'),
                              HEADER_EDITS=((b'= 5;', b'= 6;'),))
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
                self.assertEqual(self.geometry_output.read_bytes(), b'int x = 4;\n')
                self.assertEqual(identity['geometry']['compiled_sha256'], soft3d.sha256(b'int x = 4;\n'))
                self.assertEqual(self.header_output.read_bytes(), b'int width = 6;\n')
                self.assertEqual(identity['header']['compiled_sha256'], soft3d.sha256(b'int width = 6;\n'))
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

    def test_changed_geometry_engine_stops_before_anything_is_written(self):
        self.geometry.write_bytes(b'int x = 5;\n')
        for check in (soft3d.prepare, soft3d.soft3d_identity):
            with self.assertRaises((ValueError, FileNotFoundError)):
                check(self.upstream, self.build)
        with self.assertRaisesRegex(ValueError, 'pinned melonDS geometry engine source differs'):
            soft3d.prepare(self.upstream, self.build)
        self.assertFalse(self.output.exists())
        self.assertFalse(self.geometry_output.exists())

    def test_generated_directory_cannot_override_melonds_headers(self):
        soft3d.prepare(self.upstream, self.build)
        (self.output.parent / 'GPU3D_Soft.h').write_text('/* authored shadow */')
        for check in (soft3d.prepare, soft3d.soft3d_identity):
            with self.assertRaisesRegex(ValueError, 'shadows a header'):
                check(self.upstream, self.build)

    def test_changed_renderer_header_refuses_identity(self):
        soft3d.prepare(self.upstream, self.build)
        self.header_output.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'compiled software 3D renderer header source differs'):
            soft3d.soft3d_identity(self.upstream, self.build)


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
            adjusted = soft3d.adjusted(upstream, soft3d.renderer())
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
                    soft3d.adjusted(upstream, soft3d.renderer())

    def test_geometry_edits_apply_once_each_and_only_for_wide_pictures(self):
        authored = b''.join(old + b'/* authored filler */\n' for old, _ in soft3d.GEOMETRY_EDITS)
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        source = Path(work.name) / soft3d.GEOMETRY_SOURCE
        source.parent.mkdir(parents=True)
        source.write_bytes(authored)
        with patch.object(soft3d, 'GEOMETRY_LF_SHA256', soft3d.sha256(authored)):
            adjusted = soft3d.adjusted(Path(work.name), soft3d.geometry())
        for _, new in soft3d.GEOMETRY_EDITS:
            self.assertEqual(adjusted.count(new), 1)
        # The 256-wide clipping and projection stay, behind the wide test.
        self.assertIn(b'gpu.GetRenderWidth() > 256', adjusted)
        self.assertIn(b'if constexpr (attribs)', adjusted)
        self.assertIn(b'ClipAgainstPlane<0, attribs>(gpu, vertices, nverts, clipstart);', adjusted)
        self.assertIn(b': posX & 0x1FF;', adjusted)
        self.assertIn(b': posX & 0x1FFF;', adjusted)
        self.assertNotIn(b'* 256) /', adjusted)

    def test_every_file_knows_the_same_widest_picture(self):
        """A buffer, a clamp or a line shorter than the others would be written past its end."""
        root = Path(__file__).resolve().parents[1]
        widest = re.search(r'constexpr int widest = (\d+);',
                           (root / 'runtime/dev_picture_width.hpp').read_text(encoding='utf-8')).group(1).encode()
        self.assertIn(b'MaxRenderWidth = ' + widest + b';', soft3d.HEADER_EDITS[0][1])
        geometry = b''.join(new for _, new in soft3d.GEOMETRY_EDITS)
        self.assertIn(b'IvWidestPicture = ' + widest + b';', geometry)
        for line in (b'ScrolledLine[IvWidestPicture];', b'ScrolledAttrLine[IvWidestPicture];',
                     b'if (width > IvWidestPicture) width = IvWidestPicture;'):
            self.assertIn(line, geometry)


if __name__ == '__main__':
    unittest.main()
