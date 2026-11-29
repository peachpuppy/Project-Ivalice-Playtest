"""Authored build inputs for the mixer source binding. No external checkout required."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_dev_audio_source as audio


class MixerSourceTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.upstream = Path(work.name) / 'upstream'
        self.build = Path(work.name) / 'build'
        self.source = self.upstream / audio.SOURCE
        self.output = self.build / audio.STAGED
        self.source.parent.mkdir(parents=True)
        self.original = b'int selected = 1;\n'
        self.adjusted = b'int selected = 2;\n'
        self.source.write_bytes(self.original)
        pins = patch.multiple(audio, SOURCE_LF_SHA256=audio.sha256(self.original),
                              COMPILED_SHA256=audio.sha256(self.adjusted),
                              MIXER_EDITS=((b'= 1;', b'= 2;'),))
        pins.start()
        self.addCleanup(pins.stop)

    def test_both_line_endings_produce_identical_stable_output(self):
        for newline in (b'\r\n', b'\n'):
            with self.subTest(newline=newline):
                original = self.original.replace(b'\n', newline)
                self.source.write_bytes(original)
                audio.prepare(self.upstream, self.build)
                self.assertEqual(self.source.read_bytes(), original)
                self.assertEqual(self.output.read_bytes(), self.adjusted)
                identity = audio.mixer_identity(self.upstream, self.build)
                self.assertEqual(identity['source_sha256'], audio.sha256(original))
                self.assertEqual(identity['source_lf_sha256'], audio.sha256(self.original))
                self.assertEqual(identity['compiled_sha256'], audio.sha256(self.adjusted))
                with patch.object(Path, 'replace', side_effect=AssertionError('rewrote identical source')):
                    audio.prepare(self.upstream, self.build)

    def test_changed_input_or_generated_source_refuses_identity(self):
        audio.prepare(self.upstream, self.build)
        self.output.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'compiled mixer source differs'):
            audio.mixer_identity(self.upstream, self.build)
        audio.prepare(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)
        self.source.write_bytes(b'changed')
        for check in (audio.prepare, audio.mixer_identity):
            with self.assertRaisesRegex(ValueError, 'pinned runner mixer source differs'):
                check(self.upstream, self.build)
        self.assertEqual(self.output.read_bytes(), self.adjusted)

    def test_unreviewed_transform_cannot_replace_generated_source(self):
        with patch.object(audio, 'MIXER_EDITS', ((b'= 1;', b'= 3;'),)):
            with self.assertRaisesRegex(ValueError, 'adjusted mixer source differs'):
                audio.prepare(self.upstream, self.build)
        self.assertFalse(self.output.exists())

    def test_generated_directory_cannot_override_relative_runner_headers(self):
        audio.prepare(self.upstream, self.build)
        (self.output.parent / 'state.h').write_text('/* authored shadow */')
        for check in (audio.prepare, audio.mixer_identity):
            with self.assertRaisesRegex(ValueError, 'shadows an upstream header'):
                check(self.upstream, self.build)


if __name__ == '__main__':
    unittest.main()
