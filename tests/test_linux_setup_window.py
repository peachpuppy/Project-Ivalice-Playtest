"""The windows of Setup on Linux, without a window: stand-ins for zenity, kdialog, podman, Steam's tool and setup.sh.

test_linux_launcher.py loads this file, so it runs with the other Linux tests. It can also be run alone.
"""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

REPO = Path(__file__).resolve().parents[1]
FOLDER = REPO / 'tools/launcher/linux'
sys.path[:0] = [str(FOLDER), str(REPO / 'tools')]
if os.name != 'nt':
    import dialogs
    import setup_window

# Behaves like setup.sh as far as the windows can tell. The chosen file's name decides what happens.
FAKE_SETUP = r'''#!/bin/bash
cd "$(dirname "$0")"; echo "$*" >> calls.txt
file="${!#}"
echo "Project Ivalice test - Setup (Linux)"; echo
case "$*" in
  --check*wrong.nds) echo "Checking your game file..."; echo; echo "This file is not the supported version."; exit 2 ;;
  --check*) [ -f image ] || { echo; echo "No local compiler image localhost/x. No download attempted."; exit 4; }
            echo; echo "Requirements found. No build or download started."; exit 0 ;;
esac
mkdir build; echo "Translating and compiling the game..."
case "$file" in
  *fails.nds) echo; echo "Reason: the disk is full."; echo "What to do: run setup.sh again."; echo
              echo "Setup stopped (code 1) after 3 min. Details are in setup-log.txt (see README)."; exit 3 ;;
  *slow.nds) trap 'echo stopped > stopped.txt; exit 8' TERM; while :; do sleep 0.1; done ;;
esac
mkdir -p build/DevBoot/startup-1/native-build-01; touch build/DevBoot/startup-1/native-build-01/ivalice_dev_boot
echo; echo "Done in 9 min! Start the game with ./play-widescreen.sh or ./play-standard.sh. And more."
'''


def write_program(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')
    path.chmod(0o755)


class FakeProgress:
    def __init__(self, cancel):
        self.cancel = cancel

    def update(self, percent, text):
        pass

    def is_cancelled(self):
        return self.cancel

    def close(self):
        pass


class FakeWindows:
    """Answers the questions from a list, then always with no, and remembers every text."""

    def __init__(self, files=(), answers=(), cancel=False):
        self.files, self.answers, self.cancel = list(files), list(answers), cancel
        self.shown = []

    def message(self, text):
        self.shown.append(text)

    error = message

    def ask(self, text, yes, no):
        self.shown.append(text)
        return self.answers.pop(0) if self.answers else False

    def choose_file(self, title):
        return self.files.pop(0) if self.files else ''

    def progress(self, text):
        return FakeProgress(self.cancel)


@unittest.skipIf(os.name == 'nt', 'Setup on Linux')
class SetupWindowCase(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        self.root = self.folder / 'my games é' / 'project-ivalice-linux'
        self.root.mkdir(parents=True)
        self.programs = self.folder / 'programs'
        self.programs.mkdir()
        change = patch.dict(os.environ, {'PATH': '%s:%s' % (self.programs, os.environ['PATH'])})
        change.start()
        self.addCleanup(change.stop)


class WholeSetup(SetupWindowCase):
    def setUp(self):
        super().setUp()
        write_program(self.root / 'setup.sh', FAKE_SETUP)
        (self.root / 'image').touch()
        write_program(self.programs / 'steamos-add-to-steam', '#!/bin/sh\necho "$@" >> "%s/steam.txt"\n' % self.folder)

    def run_setup(self, windows):
        return setup_window.Setup(self.root, windows).run()

    def calls(self):
        return (self.root / 'calls.txt').read_text().splitlines()

    def test_a_good_setup_writes_the_entries_and_leaves_steam_alone_without_a_yes(self):
        windows = FakeWindows(['/roms/good.nds'], [True])
        self.assertEqual(self.run_setup(windows), 0)
        self.assertEqual(self.calls(), ['--check', '--check /roms/good.nds', '--offline /roms/good.nds'])
        self.assertIn('move or rename the folder', windows.shown[0])
        self.assertIn(str(self.root), windows.shown[0])
        self.assertTrue(windows.shown[1].startswith('Done in 9 min!\n\nTo play, double-click'))
        self.assertTrue(windows.shown[1].endswith('(Widescreen) to Steam?\n(16:9, much improved, please test)'))
        for name in ('Widescreen', 'Standard'):
            self.assertTrue(os.access(self.root / ('Project Ivalice (%s).desktop' % name), os.X_OK))
        self.assertFalse((self.folder / 'steam.txt').exists())

    def test_only_the_chosen_version_goes_to_steam(self):
        self.assertEqual(self.run_setup(FakeWindows(['/roms/good.nds'], [True, False, True])), 0)
        self.assertEqual((self.folder / 'steam.txt').read_text(),
                         '-ui %s/Project Ivalice (Standard).desktop\n' % self.root)

    def test_without_steams_tool_the_way_by_hand_is_shown(self):
        with patch.object(setup_window.shutil, 'which', return_value=None):
            windows = FakeWindows(['/roms/good.nds'], [True])
            self.assertEqual(self.run_setup(windows), 0)
        self.assertIn('Add a Non-Steam Game', windows.shown[-1])

    def test_a_wrong_file_can_be_replaced_by_another(self):
        windows = FakeWindows(['/roms/wrong.nds', '/roms/good.nds'], [True, True])
        self.assertEqual(self.run_setup(windows), 0)
        self.assertEqual(windows.shown[1], 'This file is not the supported version.')

    def test_nothing_is_downloaded_without_a_yes(self):
        (self.root / 'image').unlink()
        windows = FakeWindows(['/roms/good.nds'], [True, False])
        self.assertEqual(self.run_setup(windows), 4)
        self.assertEqual(windows.shown[1:], [setup_window.DOWNLOAD_QUESTION, 'Nothing was downloaded or changed.'])
        self.assertTrue(all(call.startswith('--check') for call in self.calls()))

    def test_a_yes_to_the_download_is_passed_on(self):
        (self.root / 'image').unlink()
        self.assertEqual(self.run_setup(FakeWindows(['/roms/good.nds'], [True, True])), 0)
        self.assertEqual(self.calls()[-1], '--yes /roms/good.nds')

    def test_cancel_stops_setup_and_the_folder_can_be_used_again(self):
        windows = FakeWindows(['/roms/slow.nds'], [True, True], cancel=True)
        self.assertEqual(self.run_setup(windows), setup_window.STOPPED_CODE)
        self.assertEqual((self.root / 'stopped.txt').read_text(), 'stopped\n')
        self.assertFalse((self.root / 'build').exists())
        self.assertEqual(windows.shown[-1], setup_window.STOPPED)
        self.assertEqual(self.run_setup(FakeWindows(['/roms/good.nds'], [True])), 0)

    def test_a_failure_shows_the_reason_and_the_log_and_keeps_the_folder(self):
        windows = FakeWindows(['/roms/fails.nds'], [True])
        self.assertEqual(self.run_setup(windows), 3)
        self.assertEqual(windows.shown[-1], 'Reason: the disk is full.\nWhat to do: run Setup again.\n\n'
                         'Setup stopped (code 1) after 3 min.\n\nDetails: %s/setup-log.txt' % self.root)
        self.assertTrue((self.root / 'build').exists())

    def test_a_failed_download_says_what_to_check(self):
        text = 'a\n\nPreparing the compiler image failed; details are in setup-image-log.txt.'
        words = setup_window.Setup(self.root, FakeWindows()).why_it_failed(text, 4)
        self.assertIn('Check the internet connection', words)
        self.assertIn('%s/setup-image-log.txt' % self.root, words)

    def test_a_finished_folder_offers_to_play_and_builds_nothing(self):
        self.run_setup(FakeWindows(['/roms/good.nds'], [True]))
        (self.root / 'calls.txt').unlink()
        windows = FakeWindows()
        self.assertEqual(self.run_setup(windows), 0)
        self.assertIn('is ready in this folder', windows.shown[0])
        self.assertFalse((self.root / 'calls.txt').exists())

    def test_setup_renews_the_entries_of_a_moved_folder(self):
        self.run_setup(FakeWindows(['/roms/good.nds'], [True]))
        old, self.root = self.root, self.root.with_name('moved')
        old.rename(self.root)
        self.assertEqual(self.run_setup(FakeWindows()), 0)
        entry = (self.root / 'Project Ivalice (Widescreen).desktop').read_text(encoding='utf-8')
        self.assertIn('/moved/play-widescreen.sh', entry)
        self.assertNotIn(str(old), entry)

    def test_a_second_setup_in_the_same_folder_is_noticed(self):
        with setup_window.lock_folder(self.root):
            self.assertIsNone(setup_window.lock_folder(self.root))
        with setup_window.lock_folder(self.root) as lock:
            self.assertIsNotNone(lock)


class Words(SetupWindowCase):
    def test_setup_sh_still_says_the_sentences_the_windows_look_for(self):
        script = (FOLDER / 'setup.sh').read_text(encoding='utf-8')
        for words in (setup_window.MISSING_IMAGE, setup_window.IMAGE_FAILED, 'say "Space warning: ',
                      'Translating and compiling', 'Downloading and preparing', ' Start the game with '):
            self.assertIn(words, script)

    def test_the_space_warning_is_found(self):
        self.assertEqual(setup_window.space_warning('a\nSpace warning: less than 10 GB.\nb'), 'less than 10 GB.')
        self.assertEqual(setup_window.space_warning('a\nb'), '')

    def test_progress_only_grows_through_the_steps(self):
        setup_log, percents = '', [setup_window.progress_of('', '')[0]]
        for line in ('translated 50/359 banks', 'translated 359/359 banks', 'stitching region blocks',
                     'compiling (this takes a while): 8 jobs'):
            setup_log += '10:00:00 %s\n' % line
            percents.append(setup_window.progress_of(setup_log, '')[0])
        build_log = ''
        for line in ('[  7%] Building C object a.o', '[100%] Building C object b.o',
                     '[100%] Linking CXX executable ivalice_dev_boot'):
            build_log += line + '\n'
            percents.append(setup_window.progress_of(setup_log, build_log)[0])
        percents.append(setup_window.progress_of(setup_log + '10:09:00 built /x/ivalice_dev_boot\n', build_log)[0])
        self.assertEqual(percents, [1, 3, 10, 11, 14, 19, 96, 97, 99])


class Programs(SetupWindowCase):
    """The two window programs, replaced by scripts that write down their arguments."""

    def setUp(self):
        super().setUp()
        for name in ('zenity', 'kdialog'):
            write_program(self.programs / name, '#!/bin/bash\nprintf "%%s\\n" "$@" > "%s/seen.txt"\n'
                          '[ ! -f "%s/no" ]\n' % (self.folder, self.folder))

    def both(self):
        return dialogs.Zenity('Title'), dialogs.Kdialog('Title')

    def test_yes_and_no(self):
        for windows in self.both():
            self.assertTrue(windows.ask('Question?', 'Stop', 'Continue'))
            (self.folder / 'no').touch()
            self.assertFalse(windows.ask('Question?', 'Stop', 'Continue'))
            self.assertEqual(windows.choose_file('Title'), '')
            (self.folder / 'no').unlink()

    def test_a_backslash_in_a_folder_name_survives_zenity(self):
        dialogs.Zenity('Title').message('/games/a\\new')
        self.assertIn('--text=/games/a\\\\new', (self.folder / 'seen.txt').read_text())

    def test_closing_the_progress_window_counts_as_cancel(self):
        write_program(self.programs / 'zenity', '#!/bin/bash\nread line\nexit 1\n')
        progress = dialogs.Zenity('Title').progress('Starting')
        self.assertFalse(progress.is_cancelled())
        progress.update(5, 'Working')
        progress.window.wait(timeout=10)
        self.assertTrue(progress.is_cancelled())
        progress.update(6, 'Working')  # must not fail on the closed window
        progress.close()

    def test_kde_gets_its_own_windows_and_others_zenity(self):
        write_program(self.programs / 'dbus-send', '')
        for desktop, kind in (('KDE', dialogs.Kdialog), ('GNOME', dialogs.Zenity)):
            with patch.dict(os.environ, {'DISPLAY': ':9', 'XDG_CURRENT_DESKTOP': desktop}):
                self.assertIsInstance(dialogs.find_dialogs('Title'), kind)

    def test_no_window_without_a_screen(self):
        with patch.dict(os.environ, {'DISPLAY': '', 'WAYLAND_DISPLAY': ''}):
            self.assertIsNone(dialogs.find_dialogs('Title'))


def command_of(entry, field_code=''):
    """The command line in a .desktop file, read as the format describes it."""
    line = re.search(r'^Exec=(.*)$', entry.read_text(encoding='utf-8'), re.M).group(1)
    # Inside double quotes the format has the same four escapes as the shell, so bash can take the line apart.
    words = subprocess.run(['bash', '-c', r"printf '%s\0' " + line.replace('\\\\', '\\')],
                           capture_output=True, text=True).stdout.split('\0')[:-1]
    return [str(field_code) if word == '%k' else word.replace('%%', '%') for word in words]


class Entries(SetupWindowCase):
    def test_the_setup_entry_starts_setup_beside_it(self):
        write_program(self.root / 'setup.sh', '#!/bin/bash\necho "$PWD $*"\n')
        command = command_of(FOLDER / 'Project Ivalice Setup.desktop', self.root / 'Project Ivalice Setup.desktop')
        done = subprocess.run(command, capture_output=True, text=True, cwd='/')
        self.assertEqual(done.stdout, '%s --window\n' % self.root)

    def test_the_setup_entry_opened_inside_the_archive_says_extract_first(self):
        write_program(self.programs / 'kdialog', '#!/bin/bash\necho "$@"\n')
        command = command_of(FOLDER / 'Project Ivalice Setup.desktop', self.root / 'Project Ivalice Setup.desktop')
        done = subprocess.run(command, capture_output=True, text=True, cwd='/')
        self.assertIn('Please extract the whole archive first.', done.stdout)

    def test_a_start_entry_survives_odd_folder_names(self):
        root = self.folder / 'a "b" $HOME 100% c\\d `e`'
        write_program(root / 'play.sh', '#!/bin/sh\necho started\n')
        entry = setup_window.write_start_entry(root, 'Standard', 'play.sh')
        self.assertEqual(command_of(entry), [str(root / 'play.sh')])
        self.assertFalse(setup_window.can_add_to_steam(root))


class StoppingSetup(SetupWindowCase):
    """The real setup.sh with a stand-in podman whose container does not listen to the usual stop signal."""

    def setUp(self):
        super().setUp()
        game_file = self.folder / 'authored.nds'
        game_file.write_bytes(b'AUTHORED, NOT A GAME')
        self.game_file = str(game_file)
        script = re.sub(r'(?m)^EXPECTED=.*$', 'EXPECTED=' + hashlib.sha256(game_file.read_bytes()).hexdigest(),
                        (FOLDER / 'setup.sh').read_text(encoding='utf-8'))
        write_program(self.root / 'setup.sh', script)
        for name in ('game/tools/build_from_rom.py', 'game/tools/play.py', 'tools/Containerfile',
                     'tools/ndsrecomp/IVALICE_UPSTREAM_FILES.json', 'play-standard.sh', 'play-widescreen.sh',
                     'tools/ndsrecomp/recompiler/build-ivalice/nds_recompile'):
            write_program(self.root / name, '')
        write_program(self.programs / 'podman', '''#!/bin/bash
here="$(dirname "$0")"
case "$1" in
  image) [ ! -f "$here/no-image" ] ;;
  build) echo $$ > "$here/started"; while :; do sleep 0.2; done ;;
  ps) echo "old docker.io/library/ubuntu:24.04 Storage"; echo "foreign docker.io/library/alpine:3 Storage"
      [ ! -f "$here/started" ] || echo "ours docker.io/library/ubuntu:24.04 Storage" ;;
  rm) echo "${!#}" >> "$here/removed" ;;
  run) trap "" TERM; echo $$ > "$here/started"; while :; do sleep 0.2; done ;;
  kill) echo "$2" > "$here/killed"; kill -KILL "$(cat "$here/started")" ;;
esac
''')
        if subprocess.run([sys.executable, '-c', 'import ctypes; ctypes.CDLL("libSDL2-2.0.so.0")'],
                          stderr=subprocess.DEVNULL).returncode:
            self.skipTest('setup.sh needs the SDL2 runtime')

    def stop_when_started(self, option):
        """Setup, stopped as soon as the stand-in podman works. -> (process number of podman, Setup's text)"""
        with patch.dict(os.environ, {'IVALICE_SETUP_CONTAINER': '1', 'IVALICE_SETUP_CACHE': 'off'}):
            setup = setup_window.RunningSetup(self.root, [option, self.game_file])
            started = self.programs / 'started'
            for _ in range(100):
                if started.exists() and started.read_text().strip():
                    break
                time.sleep(0.1)
            number = int(started.read_text())
            time.sleep(0.5)  # setup.sh is waiting for it now
            setup.stop()
        return number, setup.result()[1]

    def test_a_container_that_does_not_listen_is_ended_too(self):
        number, text = self.stop_when_started('--offline')
        self.assertIn('Setup was stopped.', text)
        container = (self.programs / 'killed').read_text()
        self.assertTrue(container.startswith('project-ivalice-setup-'))
        self.assertEqual((self.programs / 'removed').read_text(), container)
        with self.assertRaises(ProcessLookupError):
            os.kill(number, 0)

    def test_a_stopped_download_is_removed_from_the_disk_and_nothing_else(self):
        (self.programs / 'no-image').touch()
        number, text = self.stop_when_started('--yes')
        self.assertIn('Setup was stopped. Nothing was changed.', text)
        self.assertEqual((self.programs / 'removed').read_text(), 'ours\n')
        with self.assertRaises(ProcessLookupError):
            os.kill(number, 0)


del SetupWindowCase  # only the base of the others; without this it would be listed as a test of its own

if __name__ == '__main__':
    unittest.main()
