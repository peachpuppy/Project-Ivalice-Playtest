"""Setup on Linux for players who never open a terminal: questions, progress and result in windows.

Who calls it: setup.sh --window, which "Project Ivalice Setup.desktop" starts on a double click.
The work is done by the ordinary setup.sh underneath. This file only asks, shows how far it is, and at the end writes
the entries that start the game and offers to add them to Steam. It needs nothing but Python itself.
"""
import argparse
import fcntl
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

TOOLS = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(Path(__file__).resolve().parent), str(TOOLS)]
import dialogs
import linux_launcher

CHOOSE_TITLE = 'Select your own FFTA2 game file (North American release, .nds)'
MISSING_IMAGE = 'No local compiler image'  # the beginning of setup.sh's sentence
IMAGE_FAILED = 'Preparing the compiler image failed'
NO_WINDOW_TOOL = ('Setup cannot show its windows here. It needs zenity or kdialog.\n\n'
                  'You can also run Setup in a terminal. Open a terminal in this folder:\n%s\n\nand type: ./setup.sh')
WELCOME = ('Builds the game on this computer from your own copy.\n\n'
           'The game stays in this folder:\n%s\n\n'
           'The entries that start it, also in Steam, lead to this place. If you move or rename the folder later, '
           'open Setup in it once more to renew them.')
DOWNLOAD_QUESTION = (
    'Setup needs a compiler, and this computer has none. That is normal on SteamOS.\n\n'
    'Setup can download one now: the public Ubuntu 24.04 image from docker.io and its compiler packages from '
    'Ubuntu, about 250 MB, once. It takes 1.6 GB on the disk.\n\n'
    'Only that is downloaded. Your game file stays on this computer.')
KEEP_OPEN = ('Often 10-15 minutes, on slower computers 30 or more.\n'
             'Keep this window open and a handheld plugged in. Fans may get loud.')
STOP_QUESTION = 'Stop Setup?\n\nThe game is not ready yet. You can start Setup again later.'
STOPPED = 'Setup was stopped. Nothing is left running.\n\nTo try again, open "Project Ivalice Setup" once more.'
BY_HAND = ('by hand: in Steam, open Games > Add a Non-Steam Game to My Library > Browse. '
           'Choose All Files, then play-widescreen.sh or play-standard.sh in this folder:\n%s\n\n'
           'Leave Proton and other compatibility tools off.')

# name, play script, description
VERSIONS = (('Widescreen', 'play-widescreen.sh', '16:9, much improved, please test'),
            ('Standard', 'play-standard.sh', 'the original two screens'))

NOT_POSSIBLE = 7  # exit codes, the same numbers as in setup.sh
STOPPED_CODE = 8
SECONDS_TO_STOP = 30


# ---------- what setup.sh says ----------

def last_words(text, code):
    """The end of setup.sh's text for a window: the result, and the reason before it if the build failed."""
    paragraphs = [part.strip() for part in re.split(r'\n\s*\n', text) if part.strip()]
    wanted = paragraphs[-2:] if code == 3 else paragraphs[-1:]
    return re.sub(r'(\./)?setup\.sh', 'Setup', '\n\n'.join(wanted))


def space_warning(text):
    found = re.search(r'^Space warning: (.*)$', text, re.M)
    return found.group(1) if found else ''


def progress_of(setup_log, build_log):
    """(percent, what is being done), the same steps and words as in the Windows Setup."""
    if re.search(r'^\d\d:\d\d:\d\d built ', setup_log, re.M):
        return 99, 'Finishing setup...'
    if re.search(r'Linking (C|CXX) executable (.*/)?ivalice_dev_boot$', build_log, re.M):
        return 97, 'Linking the game...'
    if re.search(r'^\d\d:\d\d:\d\d compiling ', setup_log, re.M):
        compiled = re.findall(r'^\[ *(\d+)%\]', build_log, re.M)
        return 14 + 82 * int(compiled[-1] if compiled else 0) // 100, 'Compiling (the long part)...'
    if 'stitching region blocks' in setup_log:
        return 11, 'Preparing the translated code...'
    translated = re.findall(r'translated (\d+)/(\d+) banks', setup_log)
    if translated:
        done, total = map(int, translated[-1])
        return 3 + 7 * done // total, 'Translating the game code from your file...'
    return 1, 'Starting...'


def read(path):
    try:
        return path.read_text(encoding='utf-8', errors='replace')
    except OSError:
        return ''


# ---------- setup.sh as a program of its own ----------

class RunningSetup:
    """setup.sh in its own process group, so that one signal reaches everything it started."""

    def __init__(self, root, arguments):
        self.text = ''
        self.process = subprocess.Popen(['bash', str(root / 'setup.sh'), *arguments], stdin=subprocess.DEVNULL,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True,
                                        encoding='utf-8', errors='replace')
        self.reader = threading.Thread(target=self.listen, daemon=True)
        self.reader.start()

    def listen(self):
        for line in self.process.stdout:
            self.text += line

    def is_running(self):
        return self.process.poll() is None

    def result(self):
        code = self.process.wait()
        self.reader.join(timeout=5)
        self.process.stdout.close()
        return code, self.text

    def stop(self):
        """setup.sh ends the container or the compilers itself. It gets time for that."""
        for number, seconds in ((signal.SIGTERM, SECONDS_TO_STOP), (signal.SIGKILL, None)):
            if not self.is_running():
                return
            os.killpg(self.process.pid, number)
            try:
                self.process.wait(timeout=seconds)
            except subprocess.TimeoutExpired:
                pass


class Setup:
    def __init__(self, root, windows):
        self.root = root
        self.windows = windows
        self.build = root / 'build'

    def run(self):
        """-> exit code, the same numbers as setup.sh"""
        if linux_launcher.built(self.build):
            return self.finish('Project Ivalice is ready in this folder.')
        code, text = RunningSetup(self.root, ['--check']).result()
        needs_download = MISSING_IMAGE in text
        if code != 0 and not needs_download:
            self.windows.error(last_words(text, code))
            return code
        warning = space_warning(text)
        welcome = WELCOME % self.root + ('\n\nPlease note: ' + warning if warning else '')
        if not self.windows.ask(welcome, 'Choose game file', 'Cancel'):
            return 1
        game_file = self.choose_game_file()
        if not game_file:
            self.windows.message('No file selected. Nothing was changed.')
            return 1
        if needs_download and not self.windows.ask(DOWNLOAD_QUESTION, 'Download', 'Cancel'):
            self.windows.message('Nothing was downloaded or changed.')
            return 4
        return self.build_game(['--yes' if needs_download else '--offline', game_file])

    def choose_game_file(self):
        """The player's own file, checked by setup.sh; '' when the player gives up."""
        while True:
            path = self.windows.choose_file(CHOOSE_TITLE)
            if not path:
                return ''
            path = os.path.abspath(path)
            code, text = RunningSetup(self.root, ['--check', path]).result()
            if code == 0 or MISSING_IMAGE in text:
                return path
            if not self.windows.ask(last_words(text, code), 'Choose another file', 'Close'):
                return ''

    def build_game(self, arguments):
        setup = RunningSetup(self.root, arguments)
        try:
            finished = self.show_progress(setup)
            stopping = None if finished else self.windows.progress('Stopping...')
        finally:
            setup.stop()  # also when this program itself is asked to end
        code, text = setup.result()
        if not finished:
            self.remove_unfinished_build()
            stopping.close()
            self.windows.message(STOPPED)
            return STOPPED_CODE
        if code == 0:
            return self.finish(re.sub(r' Start the game with .*', '', last_words(text, code), flags=re.S))
        self.windows.error(self.why_it_failed(text, code))
        return code

    def show_progress(self, setup):
        """Until Setup ends (True) or the player stops it (False)."""
        started = time.monotonic()
        # The full text at once: the window keeps its left edge and would grow off a small screen.
        window = self.windows.progress(self.status('', 0)[1])
        try:
            while setup.is_running():
                window.update(*self.status(setup.text, int(time.monotonic() - started) // 60))
                time.sleep(1)
                if window.is_cancelled() and setup.is_running():
                    if self.windows.ask(STOP_QUESTION, 'Stop Setup', 'Continue'):
                        return not setup.is_running()  # it may have finished while the question was open
                    window = self.windows.progress(self.status(setup.text, 0)[1])
            return True
        finally:
            window.close()

    def status(self, text, minutes):
        if 'Translating and compiling' not in text and 'Downloading and preparing' in text:
            percent, phase = 1, 'Downloading and preparing the compiler (about 250 MB, a few minutes)...'
        else:
            build_logs = sorted(self.build.glob('DevBoot/startup-*/native-build-*/build.log'))
            percent, phase = progress_of(read(self.root / 'setup-log.txt'), read(build_logs[-1]) if build_logs else '')
        return percent, '%s\n\n%s\n%d min so far.' % (phase, KEEP_OPEN, minutes)

    def remove_unfinished_build(self):
        """setup.sh made this folder a moment ago and refuses to work in a used one. Without a game there is no save
        in it, so it can go, and the player can simply start again."""
        if not linux_launcher.built(self.build):
            shutil.rmtree(self.build, ignore_errors=True)

    def why_it_failed(self, text, code):
        words = last_words(text, code)
        if IMAGE_FAILED in words:
            return ('The compiler could not be downloaded or prepared. Nothing else was changed.\n\n'
                    'Check the internet connection and the free disk space, then start Setup again.\n\nDetails: %s'
                    % (self.root / 'setup-image-log.txt'))
        if code == 3:
            words = re.sub(r' Details are in setup-log\.txt.*', '', words)  # the full path is more useful here
            return '%s\n\nDetails: %s' % (words, self.root / 'setup-log.txt')
        return words

    def finish(self, headline):
        entries = {name: write_start_entry(self.root, name, script) for name, script, _ in VERSIONS}
        how_to_play = ('%s\n\nTo play, double-click "Project Ivalice (Widescreen)" or "Project Ivalice (Standard)" in '
                       'this folder. Your saves are kept in ~/.local/share/project-ivalice/saves.' % headline)
        if not can_add_to_steam(self.root):
            self.windows.message(how_to_play + '\n\nFor Gaming Mode, add the game to Steam ' + BY_HAND % self.root)
            return 0
        chosen = []
        before = how_to_play + '\n\nFor Gaming Mode: '
        for name, _, description in VERSIONS:  # one question each, so that every yes is a clear one
            question = '%sAdd Project Ivalice (%s) to Steam?\n(%s)' % (before, name, description)
            if self.windows.ask(question, 'Add to Steam', 'Not now'):
                chosen.append(name)
            before = ''
        if chosen:
            add_to_steam([entries[name] for name in chosen])
            self.windows.message('Steam was asked to add: %s. Look in your library under Non-Steam.\n\n'
                                 'If it does not appear, add it %s' % (', '.join(chosen), BY_HAND % self.root))
        return 0


# ---------- starting the game: entries and Steam ----------

def quoted(path):
    """A path for the Exec line of a .desktop file: quoted, with the two layers of escapes the format asks for."""
    inside = re.sub(r'(["`$\\])', r'\\\1', str(path))
    return '"%s"' % inside.replace('\\', '\\\\').replace('%', '%%')


def write_start_entry(root, name, script):
    """A file to start the game by double click. It holds the full path, because Steam needs that."""
    entry = root / ('Project Ivalice (%s).desktop' % name)
    entry.write_text('[Desktop Entry]\nType=Application\nName=Project Ivalice (%s)\nExec=%s\n'
                     'Icon=applications-games\nTerminal=false\nCategories=Game;\n' % (name, quoted(root / script)),
                     encoding='utf-8')
    entry.chmod(0o755)  # otherwise the file manager asks whether the program can be trusted
    return entry


def can_add_to_steam(root):
    """SteamOS's own tool puts the path into a line of Python, where these two characters would break it."""
    return shutil.which('steamos-add-to-steam') is not None and not re.search(r'["\\]', str(root))


def add_to_steam(entries):
    """One after the other, without waiting: the tool stays open as long as Steam if Steam was not running."""
    for entry in entries:
        subprocess.Popen(['steamos-add-to-steam', '-ui', str(entry)], stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        time.sleep(2)  # Steam takes one at a time


# ---------- start ----------

def lock_folder(root):
    """-> an open file while only this Setup works in the folder, or None when another one does"""
    try:
        handle = (root / '.setup-in-progress.lock').open('w')
    except OSError:
        return open(os.devnull)  # a read-only folder: setup.sh explains that better
    try:
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return handle
    except OSError:
        handle.close()
        return None


def end_cleanly(number, frame):
    raise SystemExit(128 + number)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True, help='the extracted folder with setup.sh')
    root = parser.parse_args().root.resolve()
    title = linux_launcher.release(root) + ' - Setup'
    windows = dialogs.find_dialogs(title)
    if windows is None:
        text = NO_WINDOW_TOOL % root
        print(text)
        linux_launcher.show(root / 'build', title, text)
        return NOT_POSSIBLE
    lock = lock_folder(root)
    if lock is None:
        windows.error('Setup is already running in this folder. Use its window.')
        return NOT_POSSIBLE
    for number in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT):
        signal.signal(number, end_cleanly)  # logging out also stops the build
    with lock:
        return Setup(root, windows).run()


if __name__ == '__main__':
    sys.exit(main())
