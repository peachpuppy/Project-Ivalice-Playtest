"""Authored build inputs for the staged 2D renderer source. No external checkout required."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_dev_video_source as video


class VideoSourceTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.upstream = Path(work.name) / 'upstream'
        self.build = Path(work.name) / 'build'
        self.source = self.upstream / video.SOURCE
        self.output = self.build / video.STAGED
        self.source.parent.mkdir(parents=True)
        self.original = b'int selected = 1;\n'
        self.adjusted = b'int selected = 2;\n'
        self.source.write_bytes(self.original)
        pins = patch.multiple(video, SOURCE_LF_SHA256=video.sha256(self.original),
                              COMPILED_SHA256=video.sha256(self.adjusted),
                              VIDEO_EDITS=((b'= 1;', b'= 2;'),))
        pins.start()
        self.addCleanup(pins.stop)

    def test_both_line_endings_produce_identical_stable_output(self):
        for newline in (b'\r\n', b'\n'):
            with self.subTest(newline=newline):
                original = self.original.replace(b'\n', newline)
                self.source.write_bytes(original)
                video.prepare(self.upstream, self.build)
                self.assertEqual(self.source.read_bytes(), original)
                self.assertEqual(self.output.read_bytes(), self.adjusted)
                identity = video.video_identity(self.upstream, self.build)
                self.assertEqual(identity['source_sha256'], video.sha256(original))
                self.assertEqual(identity['source_lf_sha256'], video.sha256(self.original))
                self.assertEqual(identity['compiled_sha256'], video.sha256(self.adjusted))
                with patch.object(Path, 'replace', side_effect=AssertionError('rewrote identical source')):
                    video.prepare(self.upstream, self.build)

    def test_changed_input_or_generated_source_refuses_identity(self):
        video.prepare(self.upstream, self.build)
        self.output.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'compiled 2D renderer source differs'):
            video.video_identity(self.upstream, self.build)
        video.prepare(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)
        self.source.write_bytes(b'changed')
        for check in (video.prepare, video.video_identity):
            with self.assertRaisesRegex(ValueError, 'pinned runner 2D renderer source differs'):
                check(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)

    def test_unreviewed_transform_cannot_replace_generated_source(self):
        with patch.object(video, 'VIDEO_EDITS', ((b'= 1;', b'= 3;'),)):
            with self.assertRaisesRegex(ValueError, 'adjusted 2D renderer source differs'):
                video.prepare(self.upstream, self.build)
        self.assertFalse(self.output.exists())

    def test_generated_directory_cannot_override_relative_runner_headers(self):
        video.prepare(self.upstream, self.build)
        (self.output.parent / 'vram.h').write_text('/* authored shadow */')
        for check in (video.prepare, video.video_identity):
            with self.assertRaisesRegex(ValueError, 'shadows an upstream header'):
                check(self.upstream, self.build)


class ReviewedVideoEditTests(unittest.TestCase):
    """The reviewed edits against an authored stand-in with the same edit locations."""
    def test_edits_apply_once_each_and_keep_the_submit_path(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        upstream = Path(work.name) / 'upstream'
        source = upstream / video.SOURCE
        source.parent.mkdir(parents=True)
        authored = b''.join(old + b'/* authored filler */\n' for old, _ in video.VIDEO_EDITS)
        source.write_bytes(authored)
        with patch.object(video, 'SOURCE_LF_SHA256', video.sha256(authored)):
            adjusted = video.adjusted(upstream)
            for old, new in video.VIDEO_EDITS:
                self.assertEqual(adjusted.count(new), 1)
            # The copy-at-submit call stays for a zero defer token (IVALICE_DEV_3D_ROWS unset).
            self.assertIn(b'job.line3d_deferred ? nullptr', adjusted)
            self.assertIn(b'nds_gpu3d_capture_line(y) : nds_gpu3d_line(y)', adjusted)
            # speed-965: the line-192 drain stays unless the late drain is switched on, and a job
            # without a slot state keeps the original fetch.
            self.assertIn(b'if (!g_iv_frame_end_late) drain_pool(NDS_GPU2D_FENCE_FRAME);', adjusted)
            self.assertIn(b'else drain_pool(NDS_GPU2D_FENCE_FRAME);', adjusted)
            self.assertIn(b'job.line3d_deferred && nds_gpu2d_dev_late_drain()', adjusted)
            self.assertIn(b'if (g_staged_bank_mask) {', adjusted)
            source.write_bytes(authored + video.VIDEO_EDITS[0][0])
            with patch.object(video, 'SOURCE_LF_SHA256', video.sha256(authored + video.VIDEO_EDITS[0][0])):
                with self.assertRaisesRegex(ValueError, 'expected one pinned 2D renderer edit location'):
                    video.adjusted(upstream)


if __name__ == '__main__':
    unittest.main()
