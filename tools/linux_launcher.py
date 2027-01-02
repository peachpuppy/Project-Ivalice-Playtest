"""Start the game on Linux/SteamOS, keep what is printed, and show why a session stopped.

play-widescreen.sh and play-standard.sh run this file. It is the twin of the
Windows launcher (tools/launcher/ivalice_launcher.c): tools/play.py does all
the work, saves included; this file only keeps its text and shows a message.

- The text goes to last-session.txt in the game folder, beside the play
  scripts (last-session-2.txt and so on while another copy of the game uses the
  first one). If the game folder cannot be written, the file is in
  ~/.local/share/project-ivalice instead.
- Started without a terminal (from Steam or a file manager), a session that ends
  with an error opens a message window that a gamepad can close. It is the small
  program that Setup builds beside the game (runtime/dev_message.cpp). Without it,
  SDL's own message box is used.
- Started from a terminal, everything is printed there as well, and the message
  is printed instead of shown.
"""
import argparse
import ctypes
import fcntl
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import traceback

sys.path.insert(0, str(Path(__file__).resolve().parent))
import play

NOT_BUILT = ('The game has not been built yet.\n\nDouble-click "Project Ivalice Setup" in this folder first, or run '
             './setup.sh there in a terminal:\n%s')
INTERRUPTED = 130  # Ctrl+C, the shells' usual code for it
MAX_LOG_BYTES = 128 * 1024 * 1024
LOG_NAMES = ['last-session.txt'] + ['last-session-%d.txt' % n for n in range(2, 10)]


def open_log(folders):
    """(open file, path) of the first free log, emptied and locked for as long as it is open; (None, None) if
    no folder can be written. The lock lets a second copy of the game choose the next name."""
    for folder in folders:
        for name in LOG_NAMES:
            path = folder / name
            try:
                folder.mkdir(parents=True, exist_ok=True)
                number = os.open(path, os.O_RDWR | os.O_CREAT | os.O_APPEND | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600)
            except OSError:
                break  # not writable (or not a plain file): the next folder
            try:
                fcntl.flock(number, fcntl.LOCK_EX | fcntl.LOCK_NB)
                # Check the locked descriptor before clearing any previous text.
                info = os.fstat(number)
                if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or info.st_size >= MAX_LOG_BYTES:
                    os.close(number)
                    break  # leave unexpected files alone and try the fallback folder
                os.ftruncate(number, 0)
                os.write(number, b'Project Ivalice: text of the last session\n')
                return number, path
            except BlockingIOError:
                os.close(number)  # another copy of the game is using it
            except OSError:
                os.close(number)  # a full disk: there is no log worth naming
                break
    return None, None


class Heard:
    """A text stream that also remembers what was written, so that the message can give the reason."""

    def __init__(self, stream):
        self.stream, self.text = stream, ''

    def write(self, text):
        self.text = (self.text + text)[-4000:]
        try:
            return self.stream.write(text)
        except OSError:
            return len(text)  # a full disk must not stop the game or hide the reason

    def flush(self):
        try:
            self.stream.flush()
        except OSError:
            pass

    def __getattr__(self, name):
        return getattr(self.stream, name)


def reason(text):
    """The short reason in what play.py printed: the part in brackets of a refused file, else the last line."""
    found = re.search(r'(?:Could not write to the save folder .*?|could not open a file of an earlier session)'
                      r' \((.*)\)\.$', text, re.M)
    if found:
        return found.group(1)
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    return lines[-1] if lines else ''


def message(code, saves, log, why=''):
    """What a player reads after exit code `code` of play.py (the texts of the Windows launcher), or None."""
    details = ('Details are in:\n%s' % log if log else 'No log could be written.')
    said = '\n\nReason: ' + why if why else ''
    if code in (0, None, INTERRUPTED):
        return None
    if code == play.REVIEW_EXIT:
        return ('The progress you saved in this session was kept, but not as your main save.\n\n'
                'The main save changed while you were playing. This happens when the game is open twice. '
                'The newer main save was not replaced.\n\n'
                'This session\'s save is in the "review" folder:\n%s\n\n'
                'To play on from it, close the game, rename current.bin in the "saves" folder, copy the review '
                'file there and name the copy current.bin.\n\n%s' % (saves / 'review', details))
    if code == play.BLOCKED_EXIT:
        return ('Project Ivalice could not write to your save folder:\n%s%s\n\n'
                'Keep the game folder. After fixing the problem, start the game again to check for recoverable saves.\n\n'
                'First check that neither the disk of that folder nor the disk of the game folder is full, and that '
                'you are allowed to change files in that folder.\n\n%s' % (saves, said, details))
    if code == play.KEPT_EXIT:
        return ('The game ended with an error, but the progress you saved was kept.\n\n%s\n\n'
                'Please say what happened when you report the problem.' % details)
    if code == play.DAMAGED_EXIT:
        return ('Your save file is damaged or is not a game save, so the game was not started. The file was not '
                'changed.\n\nCheck for a backup here:\n%s\n\n'
                'If available, check the log for a suggested .bin file.\n'
                'If you have a good backup, rename the damaged current.bin in the "saves" folder, '
                'copy that backup there and name the copy current.bin.\n'
                'If no backup exists, keep the damaged file. Check any original export.\n\n%s'
                % (saves / 'backups', details))
    if code == play.LOCKED_EXIT:
        return ('This account is not allowed to use the game folder, so the game was not started. '
                'Your saves were not changed.\n\n'
                'Extract the full archive into a new folder in your home directory and run ./setup.sh there, '
                'without sudo.\n\n'
                'Keep the old folder: it may hold progress from a session that did not close normally.\n\n%s' % details)
    if code == play.UNREAD_EXIT:
        return ('The game could not open a file that an earlier session left in the game folder, so the game was '
                'not started. The file may hold progress that is not in your main save yet.%s\n\n'
                'Keep this folder and start the game again. If this message comes back, check that you are allowed '
                'to open that file.\n\n'
                'To play on without that progress, extract the full archive into a new folder and run ./setup.sh '
                'there.\n\n%s' % (said, details))
    if code == play.TRADE_EXIT:
        return ('Trade does not work in this version yet, so the game had to stop.\n\n'
                'It needs the wireless connection to a second DS. The progress you saved is kept. '
                'Start the game again to play on.')
    return ('The game session ended with an error (code %d). '
            'Check your progress before restoring a backup.%s\n\n%s\n\n'
            'Please say what happened when you report the problem.' % (code, said, details))


def built(build):
    try:
        return play.find_exe(build.resolve()).is_file()
    except (OSError, ValueError):
        return False


def show(build, title, text):
    """Open the message window and wait until it is closed. False: nothing could be shown."""
    try:
        program = play.find_exe(build.resolve()).parent / 'ivalice_message'
        if subprocess.run([str(program)], input=(title + '\n' + text + '\n').encode('utf-8'), check=False).returncode == 0:
            return True
    except (OSError, ValueError):
        pass  # Setup has not finished, or an older build
    try:
        sdl = ctypes.CDLL('libSDL2-2.0.so.0')
        warning = 0x20  # SDL_MESSAGEBOX_WARNING
        return sdl.SDL_ShowSimpleMessageBox(warning, title.encode('utf-8'), text.encode('utf-8'), None) == 0
    except (OSError, AttributeError):
        return False


def release(root):
    """First line of VERSION.txt, for the title."""
    try:
        with (root / 'VERSION.txt').open(encoding='ascii', errors='replace') as f:
            return f.readline().strip()[:80] or 'Project Ivalice'
    except OSError:
        return 'Project Ivalice'


def started_with_sudo():
    """The saves of such a session would belong to root, and the next normal start could not write them."""
    return os.geteuid() == 0 and os.environ.get('SUDO_UID', '0') != '0'


def session(arguments):
    """play.py in this process, so that signals reach it as before. Its exit code."""
    try:
        return play.main(arguments)
    except SystemExit as stop:
        return stop.code if isinstance(stop.code, int) else 0 if stop.code is None else 1
    except KeyboardInterrupt:
        print('\nClosed with Ctrl+C. If you saved in the game, that save is picked up at the next start.')
        return INTERRUPTED
    except Exception:  # never end without a trace
        traceback.print_exc()
        return 1


def main(argv=None):
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument('--root', type=Path, required=True, help='the game folder (VERSION.txt, build, play scripts)')
    ap.add_argument('--saves', type=Path)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--help', '-h', action='store_true')
    known, rest = ap.parse_known_args(argv)
    root = known.root.resolve()
    arguments = ['--build', str(root / 'build')] + rest
    if known.saves:
        arguments += ['--saves', str(known.saves)]
    if known.check or known.help:
        return session(arguments + (['--check'] if known.check else ['--help']))
    if started_with_sudo():
        print('Please start the game without sudo. Nothing was changed.', file=sys.stderr)
        return 1
    saves = (known.saves or play.data_home() / 'saves').resolve()
    terminal = sys.stdout.isatty() or sys.stderr.isatty()
    log, path = open_log([root, play.data_home()])
    printer = None
    before = (os.dup(1), os.dup(2))
    try:
        sys.stdout.flush()
        sys.stderr.flush()
        if log is not None and terminal:
            # Both at once. It has its own process group: Ctrl+C ends the game, not the last lines of the log.
            printer = subprocess.Popen(['tee', '-a', '--output-error=warn', '/dev/fd/%d' % log], stdin=subprocess.PIPE,
                                       pass_fds=(log,), start_new_session=True)
            os.dup2(printer.stdin.fileno(), 1)
            os.dup2(printer.stdin.fileno(), 2)
            printer.stdin.close()
        elif log is not None:
            os.dup2(log, 1)  # no pipe: the game never depends on this process
            os.dup2(log, 2)
    except OSError:
        printer = None  # no tee: the terminal alone
    heard = Heard(sys.stderr)
    said = Heard(sys.stdout)
    sys.stderr, sys.stdout = heard, said
    try:
        code = session(arguments)
    finally:
        said.flush()
        heard.flush()
        sys.stderr, sys.stdout = heard.stream, said.stream
        os.dup2(before[0], 1)
        os.dup2(before[1], 2)
        if printer is not None:
            try:
                printer.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass  # a game that is still open goes on printing
    hint = heard.text or (said.text if 'launch again' in said.text else '')
    text = message(code, saves, path, reason(hint))
    if text and code not in (play.LOCKED_EXIT, play.UNREAD_EXIT) and not built(root / 'build'):
        text = NOT_BUILT % root
    if text:
        if terminal or not show(root / 'build', release(root), text):
            print('\n' + text, file=sys.stderr)
    return code


if __name__ == '__main__':
    sys.exit(main())
