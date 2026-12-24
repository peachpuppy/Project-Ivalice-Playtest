"""Synthetic launcher tests. Requires no game, saves, window, or compiler."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play


class SaveGuard(unittest.TestCase):
    def test_choices(self):
        import hashlib
        fake = {None:None, 'a':b'A'*65536, 'b':b'B'*65536, 'c':b'C'*65536,
                'new':b'N'*65536, 'short':b'bad', 'zeros':bytes(65536), 'erased':b'\xff'*65536}
        samples = [
            (None, None, 'new', True, False, 'promote'),
            ('a', 'a', 'b', True, False, 'promote'),
            ('a', 'a', 'b', False, False, 'promote'),
            ('erased', 'erased', 'b', True, False, 'promote'),
            ('zeros', 'zeros', 'b', True, False, 'promote'),
            ('a', 'erased', 'b', True, False, 'promote'),
            ('a', 'a', 'b', True, True, 'interrupted'),
            ('a', 'b', 'c', True, False, 'conflict'),
            ('a', 'b', 'a', True, False, 'unchanged'),
            ('a', 'b', 'b', True, False, 'unchanged'),
            (None, 'a', 'b', True, False, 'conflict'),
            ('a', None, 'b', True, False, 'promote'),
            ('a', 'a', 'short', True, False, 'invalid'),
            ('a', 'a', 'zeros', True, False, 'invalid'),
            ('a', 'a', 'erased', True, False, 'invalid'),
            ('a', 'a', None, True, False, 'no_output'),
            ('a', 'a', 'a', True, False, 'unchanged'),
            ('a', 'short', 'b', True, False, 'conflict'),
        ]
        for start, now, out, clean, interrupted, wanted in samples:
            with self.subTest(start=start, now=now, out=out, expected=wanted):
                key = hashlib.sha256(fake[start]).hexdigest() if start else None
                with patch.object(play, 'only_uncommitted_changes', return_value=interrupted):
                    self.assertEqual(play.commit_decision(key, fake[now], fake[out]), wanted)

    def test_old_session_cannot_replace_a_new_save(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            current = folder / 'current.bin'
            current.write_bytes(b'A'*65536)
            start = play.digest(current)
            for label in ('B', 'C'):
                out = folder / label
                out.mkdir()
                (out / 'save-memory.bin').write_bytes(label.encode()*65536)
                p = dict(current=current, out=out, start_digest=start, saves=folder)
                with play.save_transaction(folder):
                    result = play.finish(p, 0)
                self.assertEqual(result, 0 if label=='B' else play.REVIEW_EXIT)
            self.assertEqual(current.read_bytes(), b'B'*65536)
            self.assertEqual([f.read_bytes() for f in (folder/'review').iterdir()], [b'C'*65536])
            self.assertEqual([f.read_bytes() for f in (folder/'backups').iterdir()], [b'A'*65536])

    def test_retention_ignores_foreign_files_and_directories(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / '000-personal').mkdir()
            note = root / '000-note.txt'
            note.write_text('unrelated')
            with patch.object(play.time,'strftime',return_value='20261220-020000'):
                for i in range(22):
                    play.preserve_copy(root, bytes([i+1])*65536, 'save-')
                    play.prune(root, 20)
            self.assertTrue((root/'000-personal').is_dir())
            self.assertEqual(note.read_text(), 'unrelated')
            self.assertEqual(sorted(p.read_bytes()[0] for p in root.glob('save-*.bin')),list(range(3,23)))

if __name__ == '__main__':
    unittest.main()
