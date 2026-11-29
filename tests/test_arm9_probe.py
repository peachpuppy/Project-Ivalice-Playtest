"""Boundary and provenance checks; no original ROM or upstream build required."""

import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


TOOL = Path(__file__).resolve().parents[1] / "tools" / "probe_arm9_translation.py"
spec = importlib.util.spec_from_file_location("arm9_probe", str(TOOL))
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class ProbeSafetyTests(unittest.TestCase):
    def test_output_boundary_resolves_parent_components(self):
        root = Path(tempfile.gettempdir()).resolve() / "probe-root"
        self.assertFalse(probe.inside((root / ".." / "elsewhere").resolve(), root))
        self.assertFalse(probe.inside(root.with_name(root.name + "-sibling"), root))
        self.assertTrue(probe.inside(root / "child", root))

    def test_existing_output_is_never_overwritten(self):
        # main checks the source executable/revision first; emulate only these
        # read-only prerequisites, without invoking a compiler or reading a ROM.
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source"
            executable = source / "recompiler" / "build-ivalice" / "nds_recompile.exe"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"not executed")
            output = root / "existing"
            output.mkdir()
            marker = output / "keep.txt"
            marker.write_text("preserve me")
            args = [str(TOOL), "--synthetic", "--source", str(source),
                    "--out", str(output), "--public-repo", str(root / "public")]
            revision = subprocess.CompletedProcess([], 0, probe.UPSTREAM_COMMIT.encode(), b"")
            with patch.object(sys, "argv", args), patch.object(probe.subprocess, "run", return_value=revision):
                with self.assertRaisesRegex(RuntimeError, "already exists"):
                    probe.main()
            self.assertEqual(marker.read_text(), "preserve me")
            self.assertEqual(list(output.iterdir()), [marker])

    def test_retail_output_outside_private_root_rejected_before_rom_read(self):
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source"
            executable = source / "recompiler" / "build-ivalice" / "nds_recompile.exe"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"not executed")
            output = root / "wrong-output"
            args = [str(TOOL), "--rom", str(root / "private" / "missing.nds"),
                    "--private-root", str(root / "private"), "--source", str(source),
                    "--out", str(output), "--public-repo", str(root / "public")]
            revision = subprocess.CompletedProcess([], 0, probe.UPSTREAM_COMMIT.encode(), b"")
            with patch.object(sys, "argv", args), patch.object(probe.subprocess, "run", return_value=revision):
                with self.assertRaisesRegex(RuntimeError, "child of the private root"):
                    probe.main()
            self.assertFalse(output.exists())

    def test_changed_generated_bytes_fail_provenance(self):
        # A non-game one-instruction record. The generated validation differs
        # from the independently supplied input; addresses alone cannot pass.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "fixture.c").write_text("/* 02010000  02010000 A bx r14 */\n")
            (root / "fixture_dispatch.c").write_text(
                "static const uint8_t validation_bytes[] = {0x00u,0x00u,0x00u,0x00u,};\n"
                "static const NdsStaticValidation validation = {0x02010000u, 4u, validation_bytes, 0, 0u};\n")
            with self.assertRaisesRegex(RuntimeError, "differ from the original"):
                probe.verify_provenance(root, "fixture", bytes.fromhex("1eff2fe1"), 0x02010000, None)


if __name__ == "__main__":
    unittest.main()
