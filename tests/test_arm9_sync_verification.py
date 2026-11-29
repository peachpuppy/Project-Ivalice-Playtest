"""Dummy paths and authored bytes only; no private evidence or native run."""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from native_sync_verification import scoped_digest,dispatch_words

class SyncVerificationTests(unittest.TestCase):
    def test_private_ancestor_must_not_admit_public_file(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t);repo=root/'public';repo.mkdir();p=repo/'dummy';p.write_bytes(b'authored')
            with patch('arm9_memory_probe.REPO',repo):
                with self.assertRaisesRegex(RuntimeError,'outside repository'):
                    scoped_digest(p,hashlib.sha256(b'authored').hexdigest(),repo,root)
    def test_public_source_may_not_escape(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t);repo=root/'public';repo.mkdir();p=root/'dummy';p.write_bytes(b'authored')
            with self.assertRaisesRegex(ValueError,'escapes'):
                scoped_digest(p,hashlib.sha256(b'authored').hexdigest(),repo,root,True)
    def test_scoped_valid_files_and_changed_digest(self):
        with tempfile.TemporaryDirectory() as t:
            root=Path(t);repo=root/'public';repo.mkdir();p=root/'dummy';p.write_bytes(b'authored');sha=hashlib.sha256(b'authored').hexdigest()
            with patch('arm9_memory_probe.REPO',repo):
                self.assertEqual(scoped_digest(p,sha,repo,root),sha)
                with self.assertRaisesRegex(ValueError,'changed'):scoped_digest(p,'0'*64,repo,root)
            q=repo/'dummy';q.write_bytes(b'authored');self.assertEqual(scoped_digest(q,sha,repo,root,True),sha)
    def test_dispatch_requires_exact_authored_words_and_coverage(self):
        text='static const uint8_t s_bytes[] = {0x01u,0x00u,0xa0u,0xe3u};\nstatic const NdsStaticValidation s = {0x02010000u, 4u, 0};'
        dispatch_words(text,{0x02010000:0xe3a00001})
        for bad in ({0x02010000:0xe3a00002},{0x02010004:0xe3a00001},{}, {0x02010000:0xe3a00001,0x02010004:0xe12fff1e}):
            with self.assertRaises(ValueError):dispatch_words(text,bad)
        with self.assertRaises(ValueError):dispatch_words(text.replace('4u','8u'),{0x02010000:0xe3a00001})

if __name__=='__main__':unittest.main()
