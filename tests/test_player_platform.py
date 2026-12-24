import sys
from pathlib import Path, PurePosixPath
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play


class PlatformResolution(unittest.TestCase):
    def test_data_dir(self):
        for base, user_home, expected in [
            (None, "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("", "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("rel", "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("/run/media/SD Card/data", "/home/deck", "/run/media/SD Card/data/project-ivalice"),
            ("/home/deck/data/", "/home/deck", "/home/deck/data/project-ivalice"),
        ]:
            with self.subTest(base=base):
                self.assertEqual(play.xdg_data_home(base, PurePosixPath(user_home)), PurePosixPath(expected))

    def test_select_native_game(self):
        for windows, files, expected in [
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"),
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot"], None),
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], None),
            (False, ["startup-20261128-966/native-build-11/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot"], "startup-20261128-966/native-build-11/ivalice_dev_boot"),
            (True, [], None),
        ]:
            with self.subTest(files=files), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                for item in files:
                    target = root / 'DevBoot' / item
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.touch()
                if expected is None:
                    with self.assertRaises(ValueError):
                        play.find_exe(root, windows=windows)
                else:
                    self.assertEqual(play.find_exe(root, windows=windows), root / 'DevBoot' / expected)


if __name__ == '__main__':
    unittest.main()
