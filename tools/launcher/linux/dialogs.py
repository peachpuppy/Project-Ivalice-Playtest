"""Small windows for Setup on Linux, made with zenity or kdialog, whichever this computer has.

Who calls it: setup_window.py beside this file. SteamOS has both programs. The two classes have the same functions,
so the caller does not care which one it got.
"""
import os
import re
import shutil
import subprocess

WIDTH = 520


def find_dialogs(title):
    """-> Zenity or Kdialog, or None when this computer cannot show a window this way."""
    if not (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):
        return None
    has_kdialog = shutil.which('kdialog') and shutil.which('dbus-send')  # the second one moves the progress bar
    is_kde = 'KDE' in os.environ.get('XDG_CURRENT_DESKTOP', '').split(':')
    if has_kdialog and is_kde:  # SteamOS has both; kdialog opens the file window the player knows
        return Kdialog(title)
    if shutil.which('zenity'):
        return Zenity(title)
    return Kdialog(title) if has_kdialog else None


def run(command):
    """-> (exit code, what it printed)"""
    done = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          encoding='utf-8', errors='surrogateescape')
    return done.returncode, done.stdout.rstrip('\n')


class Zenity:
    def __init__(self, title):
        self.title = title

    def command(self, kind, *options):
        return ['zenity', kind, '--title=' + self.title, '--width=%d' % WIDTH, *options]

    @staticmethod
    def literal(text):
        """zenity reads \\n and similar in its texts. A backslash in a folder name must stay one."""
        return text.replace('\\', '\\\\')

    def message(self, text):
        run(self.command('--info', '--no-markup', '--text=' + self.literal(text)))

    def error(self, text):
        run(self.command('--error', '--no-markup', '--text=' + self.literal(text)))

    def ask(self, text, yes, no):
        code, _ = run(self.command('--question', '--no-markup', '--text=' + self.literal(text),
                                   '--ok-label=' + yes, '--cancel-label=' + no))
        return code == 0

    def choose_file(self, title):
        code, path = run(['zenity', '--file-selection', '--title=' + title,
                          '--file-filter=DS game files (*.nds) | *.nds *.NDS', '--file-filter=All files | *'])
        return path if code == 0 else ''

    def progress(self, text):
        return ZenityProgress(self.command('--progress', '--percentage=0', '--text=' + text))


class ZenityProgress:
    def __init__(self, command):
        self.window = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                                       stderr=subprocess.DEVNULL, text=True)

    def update(self, percent, text):
        try:
            self.window.stdin.write('%d\n# %s\n' % (percent, text.replace('\n', '\\n')))
            self.window.stdin.flush()
        except BrokenPipeError:
            pass  # cancelled a moment ago: is_cancelled() says so

    def is_cancelled(self):
        """Cancel, the Escape key and closing the window all end zenity."""
        return self.window.poll() is not None

    def close(self):
        self.window.terminate()
        self.window.wait()
        try:
            self.window.stdin.close()
        except BrokenPipeError:
            pass  # the last text was never read


class Kdialog:
    def __init__(self, title):
        self.title = title

    def command(self, *options):
        return ['kdialog', '--title', self.title, *options]

    def message(self, text):
        run(self.command('--msgbox', text))

    def error(self, text):
        run(self.command('--error', text))

    def ask(self, text, yes, no):
        code, _ = run(self.command('--yes-label', yes, '--no-label', no, '--yesno', text))
        return code == 0

    def choose_file(self, title):
        code, path = run(['kdialog', '--title', title, '--getopenfilename', os.path.expanduser('~'),
                          'DS game files (*.nds *.NDS)\nAll files (*)'])
        return path if code == 0 else ''

    def progress(self, text):
        return KdialogProgress(self.command('--progressbar', text, '100'))


class KdialogProgress:
    """kdialog prints the name under which its progress window takes messages on the desktop's message bus."""

    def __init__(self, command):
        self.window = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                       stderr=subprocess.DEVNULL, text=True)
        self.address = self.window.stdout.readline().split()
        self.send('org.kde.kdialog.ProgressDialog.showCancelButton', 'boolean:true')

    def send(self, function, *values):
        """-> what the window answered, or None when it is gone"""
        if len(self.address) != 2:
            return None
        service, path = self.address
        code, answer = run(['dbus-send', '--session', '--print-reply', '--dest=' + service, path, function, *values])
        return answer if code == 0 else None

    def update(self, percent, text):
        self.send('org.freedesktop.DBus.Properties.Set', 'string:org.kde.kdialog.ProgressDialog', 'string:value',
                  'variant:int32:%d' % percent)
        self.send('org.kde.kdialog.ProgressDialog.setLabelText', 'string:' + text)

    def is_cancelled(self):
        answer = self.send('org.kde.kdialog.ProgressDialog.wasCancelled')
        return answer is None or bool(re.search(r'boolean true', answer))

    def close(self):
        self.send('org.kde.kdialog.ProgressDialog.close')
        self.window.stdout.close()
        try:
            self.window.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.window.terminate()
