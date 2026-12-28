"""Play Project Ivalice from a build made by tools/build_from_rom.py.

usage: play.py --build DIR [--version widescreen|standard] [--saves DIR] [--controls FILE] [--check]

Your save lives in your own user folder (see --saves). Every session plays on a
scratch copy; after the window is closed normally and the game wrote a new save,
the old save is moved to backups/ (newest 20 kept) and the new one becomes current.
If a session ends without this step (the console window was closed, the PC lost
power, ...), the next start takes over that session's save, provided it started
from the save that is still current. Progress of a session that started from an
older save goes to review/ and never replaces current.bin.

Buttons can be changed in controls.ini in the same user folder. It is written,
fully commented, on the first run; delete it to get the defaults back.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import time
import uuid
from contextlib import contextmanager
from pathlib import Path, PurePosixPath

from ffta2_save_commit import holds_no_save, is_interrupted_first_save, only_uncommitted_changes

HERE = Path(__file__).resolve().parent
RUNNER = HERE / 'run_dev_boot.py'
KEEP_BACKUPS = 20
KEEP_RUNS = 5
SAVE_BYTES = 65536
# Older launchers sometimes kept a blank chip instead of leaving the profile empty.
EMPTY_STARTS = (None, hashlib.sha256(bytes(SAVE_BYTES)).hexdigest(), hashlib.sha256(b'\xff' * SAVE_BYTES).hexdigest())
# Exit codes that the Windows launcher (tools/launcher/ivalice_launcher.c) explains in its message box.
REVIEW_EXIT = 3   # this session's save was put in the review folder
BLOCKED_EXIT = 4  # the save folder could not be written; the progress waits for the next start
KEPT_EXIT = 5     # the game program reported an error, but this session's save was kept as usual
DAMAGED_EXIT = 6  # current.bin is not a complete game save; the game was not started
RECOVERED_NOTICE = "Recovered your save after an unexpected close."
RECOVERED_PREFIX = 'Recovered progress from '
# Shown when a dead session's save could not simply be taken over because newer progress exists.
REVIEW_NOTICE = ("A session that didn't close normally had other progress. "
                 "It was put in the review folder next to your save; your current save was not changed.")
MIXED_NOTICE = ("Recovered your save after an unexpected close. "
                "Other progress is in the review folder next to your save.")

# Native speed-ups of build 966; every one is checked against the reference
# interpreter (same instruction counts, screens and save bytes).
SPEED = {
    'IVALICE_DEV_NATIVE_SLICE': '128', 'IVALICE_DEV_NATIVE_SLICE_HALT': 'jump',
    'IVALICE_DEV_NATIVE_GEN': '1', 'IVALICE_DEV_NATIVE_CARD': '1', 'IVALICE_DEV_NATIVE_SEARCH': '1',
    'IVALICE_DEV_NATIVE_MATH': '1', 'IVALICE_DEV_NATIVE_MI': '1', 'IVALICE_DEV_ROM_RAM': '1',
    'IVALICE_DEV_BLOCKS': 'lean', 'IVALICE_DEV_NATIVE_GXWAIT': '1', 'IVALICE_DEV_NATIVE_RAMPOLL': '1',
    'IVALICE_DEV_BLOCK_ROW_MAP': '1', 'IVALICE_DEV_BLOCKS_CHAIN': '1', 'IVALICE_DEV_BUS_FAST': '1',
    'IVALICE_DEV_NATIVE_WAIT_JUMP': '1', 'IVALICE_DEV_NATIVE_HALT7_SKIP': '1',
    'IVALICE_DEV_NATIVE_CARD_LONG': '1', 'IVALICE_DEV_3D_WAIT': 'vblank', 'IVALICE_DEV_3D_START': '192',
    'IVALICE_DEV_3D_ROWS': 'worker', 'IVALICE_DEV_3D_BANDS': '2', 'IVALICE_DEV_2D_WORKERS': '2',
}
# Opt-in widescreen mod: one 16:9 screen with redrawn layouts.
WIDESCREEN = {
    'IVALICE_DEV_WIDE': '1', 'IVALICE_DEV_LAYOUT': 'single-hud', 'IVALICE_DEV_WIDE_EFFECTS': '1',
    'IVALICE_DEV_WIDE_BACKDROP': '1', 'IVALICE_DEV_SHOP_PANEL': '1', 'IVALICE_DEV_WIDE_TERRAIN': '1',
    'IVALICE_DEV_CLAN_MENU': '1',
}

CONTROLS = ('Arrows: D-pad | Z or A: DS A (confirm) | X or B: DS B (back)\n'
            'S: DS X | Y: DS Y | Enter: Start | Shift: Select | Q / W: L / R\n'
            'A connected gamepad also works.\n'
            'F5: save state | F8: load state (also in the State menu on Windows)\n'
            'Save states never change your in-game save.\n'
            'Hold Tab or an unassigned R2/RT: fast-forward | Hold Esc (1.5 s) or close the window to quit\n'
            'Always save in the game before closing; only the game\'s own save is kept.')

# Written once to the user folder (controls.ini) and passed to the game as
# IVALICE_DEV_CONTROLS. Every line below states the built-in default, so an
# untouched file plays exactly like no file.
DEFAULT_CONTROLS_INI = """\
# Project Ivalice - controls
#
# Change which keyboard keys and gamepad buttons press each DS button.
# Save this file and start the game again; changes apply on the next start.
# Delete this file to get the defaults back (it is written again, unchanged).
#
# How a line works:
#   DS button = keys            keyboard, several keys separated by commas
#   pad.DS button = buttons     gamepad, several buttons separated by commas
#   none                        leaves that DS button with no key / no button
# A line replaces the whole list for that one DS button. Buttons you do not
# list keep their defaults. Names are not case-sensitive. A '#' or ';' starts
# a comment. A line the game cannot read is reported in the game's log, and
# that DS button keeps its default.
#
# DS buttons: A B X Y L R Start Select Up Down Left Right
#
# Keyboard keys:
#   A-Z, 0-9, F1-F9, F12, Up, Down, Left, Right, Enter, Space, Backspace,
#   Shift, Ctrl, Insert, Delete, Home, End, PageUp, PageDown, Num0-Num9,
#   Comma, Period, Slash, Semicolon, Quote, LeftBracket, RightBracket,
#   Minus, Equals, Backslash, Backquote
# Save states (keyboard only, also in the State menu on Windows):
#   SaveState = F5
#   LoadState = F8
# Remove the '#' and change the key to rebind; "none" turns the key off.
# Loading a state never changes your in-game save.
#
#   Kept for the game window (cannot be used here): Esc (hold to quit),
#   Tab (fast-forward), I (both DS screens), J (objective panel or clan page), F2, F11,
#   F10 and Alt.
#
# Gamepad buttons, by position (Xbox and PlayStation names both work):
#   South / Cross       East / Circle       West / Square    North / Triangle
#   L1 / LB             R1 / RB             L2 / LT          R2 / RT
#   Start / Options / Menu         Select / Back / Create / Share / View
#   DUp DDown DLeft DRight  (the D-pad; the left stick always moves it too)
#   L3 and R3 are reserved. In Widescreen, L3 works like J and R3 like I.
#   L2 is unused by default. Hold R2 to fast-forward unless you assign it
#   to a DS button. Tab still works after you reassign R2.
#
# Example: confirm on Space as well, and use the triggers for L and R:
#   A = Z, A, Space
#   pad.L = L1, L2
#   pad.R = R1, R2

[keyboard]
A = Z, A
B = X, B
X = S
Y = Y
L = Q
R = W
Start = Enter
Select = Shift
Up = Up
Down = Down
Left = Left
Right = Right

[gamepad]
pad.A = South
pad.B = East
pad.X = North
pad.Y = West
pad.L = L1
pad.R = R1
pad.Start = Start
pad.Select = Select
pad.Up = DUp
pad.Down = DDown
pad.Left = DLeft
pad.Right = DRight
"""


def xdg_data_home(value, home):
    base = PurePosixPath(value or '')
    if not base.is_absolute():
        base = home / '.local/share'
    return base / 'project-ivalice'


def data_home():
    if os.name == 'nt':
        return Path(os.environ.get('LOCALAPPDATA') or Path.home() / 'AppData/Local') / 'ProjectIvalice'
    return Path(xdg_data_home(os.environ.get('XDG_DATA_HOME'), Path.home()))


def ensure_controls(path):
    """Write the commented default controls file once; never overwrite the player's file."""
    if path.exists():
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        with path.open('x', encoding='utf-8') as f:
            f.write(DEFAULT_CONTROLS_INI)
    except FileExistsError:
        return False
    return True


def find_exe(build, *, windows=os.name == 'nt'):
    """The newest native build under BUILD/DevBoot/startup-*/native-build-*/."""
    name = 'ivalice_dev_boot.exe' if windows else 'ivalice_dev_boot'
    found = [d / name for d in sorted((build / 'DevBoot').glob('startup-*/native-build-*')) if (d / name).is_file()]
    if not found:
        raise ValueError('no built game for this platform under ' + str(build) + ' (run tools/build_from_rom.py first)')
    return found[-1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def has_save_file(path):
    """Only a missing file is safe to treat as absent. is_file() can hide access and disk errors."""
    try:
        mode = path.stat().st_mode
    except FileNotFoundError:
        return False
    if not stat.S_ISREG(mode):
        raise OSError('Expected a regular file at ' + str(path))
    return True


def backup_files(folder):
    """The launcher's own save copies in this folder, oldest first."""
    pattern = re.compile(r'save-\d{8}-\d{6}(?:-\d{6})?\.bin', re.ASCII)
    copies = []
    for path in folder.iterdir():
        if not pattern.fullmatch(path.name):
            continue
        # A hidden entry could make a copy due for rotation look safe to keep in backups alone.
        info = path.lstat()
        if stat.S_ISREG(info.st_mode) and info.st_size == SAVE_BYTES:
            copies.append(path)
    return sorted(copies, key=lambda path: (path.name[:20], len(path.name), path.name))


def prune(folder, keep, protect=None):
    """Remove the oldest copies, but never `protect` (the one just written, whatever the clock says)."""
    try:
        items = backup_files(folder)
    except OSError:
        # Publication already succeeded. Leave all copies for the next save if the list is uncertain.
        return
    for old in [p for p in items if p != protect][:max(0, len(items) - keep)]:
        try:
            old.unlink()
        except OSError:
            pass  # read-only or in use; it is tried again after the next save


@contextmanager
def save_transaction(saves):
    """Serialize only reading or committing progress. The OS releases a held lock on exit."""
    saves.mkdir(parents=True, exist_ok=True)
    with (saves / '.save.lock').open('a+b') as lock:
        try:
            if os.name == 'nt':
                import msvcrt
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_LOCK, 1)
            else:
                import fcntl
                fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        except OSError as exc:
            raise OSError('Save folder busy. Nothing was replaced.') from exc
        yield


def blank(data):
    """An untouched save chip. v0.4.6 could store one as current.bin; it holds no progress."""
    return data in (bytes(SAVE_BYTES), b'\xff' * SAVE_BYTES)


def commit_decision(start, current, output, closing=True):
    """What to do with a session's output. `closing`: the session ends now (not a later recovery)."""
    if output is None:
        return 'no_output'
    if len(output) != SAVE_BYTES or blank(output):
        return 'invalid'
    if holds_no_save(output):
        return 'no_save'
    if start in EMPTY_STARTS and is_interrupted_first_save(output):
        return 'interrupted'
    if closing and current is not None and (blank(current) or holds_no_save(current)):
        return 'interrupted' if only_uncommitted_changes(current, output) else 'promote'
    if current is None:
        # Nothing can be overwritten. But if the save was removed after a session died, the
        # player may have done that on purpose: do not bring the old progress back by itself.
        return 'promote' if closing or start is None else 'conflict'
    if len(current) != SAVE_BYTES:
        return 'conflict'
    now = hashlib.sha256(current).hexdigest()
    if hashlib.sha256(output).hexdigest() in (start, now):
        return 'unchanged'
    if start != now:
        return 'conflict'
    if only_uncommitted_changes(current, output):
        return 'interrupted'
    return 'promote'


def preserve_copy(folder, data, prefix):
    folder.mkdir(parents=True, exist_ok=True)
    stem = prefix + time.strftime('%Y%m%d-%H%M%S')
    # Pruning may have freed earlier suffixes in this same second. Reusing one
    # would make the most recent backup look like the oldest.
    suffix = re.compile(re.escape(stem) + r'(?:-([0-9]{6}))?\.bin')
    last = max((int(m.group(1) or 0) for p in folder.glob(stem + '*.bin')
                if (m := suffix.fullmatch(p.name))), default=-1)
    # The name appears only when the copy is complete, so a full disk cannot leave a cut-off
    # file that looks like a good save.
    tmp = folder / ('.saving-' + uuid.uuid4().hex)
    try:
        with tmp.open('xb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        for n in range(last + 1, 1000000):
            target = folder / (stem + ('-%06d' % n if n else '') + '.bin')
            if target.exists():
                continue
            try:
                os.rename(tmp, target)
            except FileExistsError:
                continue
            return target
    finally:
        tmp.unlink(missing_ok=True)
    raise OSError('No free backup filename')


def copy_of(folder, data):
    """Only a review copy is safe if review and backups lead to the same folder."""
    if folder.is_dir():
        for path in sorted(folder.glob('review-*.bin')):
            # A link to a rotating backup can lose its target during this same recovery.
            info = path.lstat()
            if stat.S_ISREG(info.st_mode) and info.st_size == len(data) and path.read_bytes() == data:
                return path
    return None


def has_retained_backup(saves, data):
    """Only count a copy that will survive this recovery's possible backup rotation."""
    folder = saves / 'backups'
    if not folder.is_dir():
        return False
    # We can still find a session to promote later in the scan. Reserve one slot
    # for the current save, even if the system clock puts that copy first.
    history = backup_files(folder)
    first = max(0, len(history) + 1 - KEEP_BACKUPS)
    return any(path.read_bytes() == data for path in history[first:])


def keep_for_review(saves, data):
    """Keep other progress next to the save, once. Returns the copy."""
    return copy_of(saves / 'review', data) or preserve_copy(saves / 'review', data, 'review-')


def backup_before_replace(backups, prior):
    """Reuse a copy made by an earlier failed attempt to replace current.bin."""
    made = backup_files(backups)
    if made and made[-1].read_bytes() == prior:
        return made[-1]
    # After a clock rollback, check only the newest copy at or before now.
    # A restored save matching older history still needs a fresh backup.
    now = 'save-' + time.strftime('%Y%m%d-%H%M%S')
    if made and made[-1].name[:20] > now:
        candidate = next((path for path in reversed(made) if path.name[:20] <= now), None)
        if candidate is not None:
            try:
                if candidate.read_bytes() == prior:
                    return candidate
            except OSError:
                pass  # An unreadable older backup cannot stand in for a fresh copy.
    return preserve_copy(backups, prior, 'save-')


def replace_current(saves, current, data):
    """Publish exactly the bytes that passed validation, preserving the prior save."""
    backups = saves / 'backups'
    backups.mkdir(parents=True, exist_ok=True)
    kept = None
    if has_save_file(current):
        prior = current.read_bytes()
        kept = backup_before_replace(backups, prior)
        if os.name == 'nt' and not os.access(current, os.W_OK):
            os.chmod(current, stat.S_IREAD | stat.S_IWRITE)  # e.g. copied from a read-only medium
    tmp = saves / ('.saving-' + uuid.uuid4().hex)
    try:
        with tmp.open('xb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, current)
    finally:
        discard(tmp)
    prune(backups, KEEP_BACKUPS, protect=kept)


# Session markers: build/DevBoot/startup-*/session-STAMP.json is written before the game
# starts and removed once finish() has handled the run-STAMP folder. A marker that is still
# there at the next start means that session ended without finish() (console window closed,
# process tree killed, power loss).
def marker_path(package, out):
    return package / ('session-' + out.name[len('run-'):] + '.json')


def can_prune_run(package, run):
    """Keep the run if its recovery marker exists or cannot be inspected."""
    try:
        marker_path(package, run).lstat()
    except FileNotFoundError:
        return True
    except OSError:
        return False
    return False


def profile_key(current):
    """Bind new recovery records to a save directory without recording its path."""
    return hashlib.sha256(os.fsencode(os.path.normcase(str(current.resolve())))).hexdigest()


def write_marker(package, out, current, source_hash):
    data = {'run': out.name, 'pid': os.getpid(), 'started': time.strftime('%Y-%m-%d %H:%M:%S'),
            'source_sha256': source_hash, 'profile': profile_key(current)}
    path = marker_path(package, out)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data), encoding='utf-8')
    os.replace(tmp, path)
    return path


# Every session holds session-STAMP.lock open. The launcher, its helper and the game program share
# that one open file, so the operating system frees it only when the last of them has ended, and
# always frees it after a crash or power loss. (A process number can be reused by another program.)
def hold_session(path):
    """Open and lock this session's file. Returns a handle for release_session, or None if in use."""
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                                       wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        # Read and write access, shared with nobody, created if missing.
        handle = kernel.CreateFileW(str(path), 0xC0000000, 0, None, 4, 0x80, None)
        if handle in (None, ctypes.c_void_p(-1).value):
            code = ctypes.get_last_error()
            if code == 32:  # ERROR_SHARING_VIOLATION
                return None
            raise ctypes.WinError(code)
        return handle
    import fcntl
    fd = os.open(str(path), os.O_RDWR | os.O_CREAT, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        os.close(fd)
        return None
    except OSError:
        os.close(fd)
        raise
    return fd


def release_session(held):
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        ctypes.windll.kernel32.CloseHandle(wintypes.HANDLE(held))
    else:
        os.close(held)


def lock_options(held):
    """subprocess options that hand the open session file to the helper."""
    if os.name == 'nt':
        os.set_handle_inheritable(held, True)
        return {'close_fds': False}  # Python makes only the standard streams and this handle inheritable
    return {'pass_fds': (held,)}


def lock_environment(env, held):
    """Tells run_dev_boot.py which open file to hand on to the game program."""
    return dict(env, IVALICE_SESSION_LOCK=str(held))


def session_open(marker, data):
    """True while any program of that session is still running."""
    lock = marker.with_suffix('.lock')
    if not has_save_file(lock):
        return still_running(data.get('pid'))  # written by v0.4.6 or an earlier test version
    held = hold_session(lock)
    if held is None:
        return True
    release_session(held)
    return False


def still_running(pid):
    """True when that launcher process is still alive (then its session is not abandoned)."""
    if not isinstance(pid, int) or pid <= 0 or pid == os.getpid():
        return False
    if os.name == 'nt':
        import ctypes
        kernel = ctypes.windll.kernel32
        handle = kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return False
        code = ctypes.c_ulong()
        ok = kernel.GetExitCodeProcess(handle, ctypes.byref(code))
        kernel.CloseHandle(handle)
        return bool(ok) and code.value == 259  # STILL_ACTIVE
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


def previous_save_note(before):
    """An older launcher may have left a blank chip with no progress to restore."""
    if before is None or blank(before) or holds_no_save(before):
        return ''
    return ' The previous save is in backups/.'


def recover(package, saves, current, apply=True):
    """Handle every session that ended without finish(). The newest one that started from the
    save that is still current and holds a different, complete save becomes the current save.
    Other new progress of this save folder goes to review/. Returns a message, or None."""
    baseline = current.read_bytes() if has_save_file(current) else None
    pending = None
    messages = []
    for path in sorted(package.glob('session-*.json'), reverse=True):
        try:
            data = json.loads(path.read_text(encoding='utf-8'))
            name = data['run']
            if not isinstance(name, str) or not re.fullmatch(r'run-[0-9]{8}-[0-9]{6}(?:-[a-f0-9]{32})?', name):
                continue
            run = package / name
            if marker_path(package, run) != path or run.is_symlink() or run.resolve().parent != package.resolve():
                continue
            if 'profile' in data and data['profile'] != profile_key(current):
                continue
            if 'source_sha256' not in data:
                continue
            if session_open(path, data):
                continue  # another window of the game is open right now
        except (OSError, ValueError, KeyError, TypeError, RuntimeError):
            continue
        produced = run / 'save-memory.bin'
        source = data['source_sha256']
        if produced.is_symlink():
            continue
        save = None
        if has_save_file(produced):
            try:
                save = produced.read_bytes()
            except PermissionError:
                continue  # on Windows the game still has this file open: that window is still running
        decision = commit_decision(source, baseline, save, closing=False)
        if pending is not None and decision in ('promote', 'conflict'):
            decision = 'unchanged' if save == pending[1] else 'conflict'
        if decision == 'conflict' and not_finished(run, source, save):
            decision = 'interrupted'
        if decision == 'conflict' and has_retained_backup(saves, save):
            decision = 'unchanged'  # it was the current save before, and is still in backups/
        if decision == 'conflict':
            # The current save moved on without this session. Never replace it, but never
            # leave the other progress behind unmentioned in the build folder either.
            if not apply:
                messages.append('A session that did not close normally (%s) has other progress; '
                                'it will be put in the review folder.' % run.name)
                continue
            kept = keep_for_review(saves, save)
            retire(path)
            messages.append('A session that did not close normally (%s) had other progress. '
                            'Separate copy in the review folder: %s' % (run.name, kept))
            continue
        if decision != 'promote':
            if apply:
                retire(path)  # nothing new was saved in that session
            continue
        # Compare every session with the same starting save. Publish only after the older
        # records are handled, so even a retry cannot chain an older result onto this one.
        pending = path, save, run.name
    if pending is not None:
        path, save, name = pending
        if not apply:
            messages.append('A session that did not close normally (%s) has newer progress; it will be kept.' % name)
        else:
            replace_current(saves, current, save)
            retire(path)
            message = RECOVERED_PREFIX + name + ' after an unexpected close.'
            messages.append(message + previous_save_note(baseline))
    return '\n'.join(messages) or None


def retire(marker):
    """Forget a dead session once its save is handled, with the scratch copy it started from."""
    staged = marker.with_name('save-in-' + marker.stem[len('session-'):] + '.bin')
    if not staged.is_symlink():
        discard(staged)
    try:
        # Another launcher can recover this session between releasing the lock and closing.
        marker.unlink(missing_ok=True)
    except OSError:
        # Its save is safe already. Empty the record, or it could undo a backup restored later.
        marker.write_text('{}', encoding='utf-8')
    discard(marker.with_suffix('.lock'))


def discard(path):
    """Remove a leftover work file; if it is in use, leaving it does no harm."""
    try:
        path.unlink()
    except OSError:
        pass


def not_finished(run, source, save):
    """True when a session's save is only a write the game never completed."""
    begin = run / 'save-source.bin'
    if source is None or begin.is_symlink() or not has_save_file(begin):
        return False
    data = begin.read_bytes()
    return hashlib.sha256(data).hexdigest() == source and only_uncommitted_changes(data, save)


class DamagedSave(ValueError):
    pass


def plan(args):
    build = args.build.resolve()
    exe = find_exe(build)
    package = exe.parent.parent
    saves = (args.saves or data_home() / 'saves').resolve()
    current = saves / 'current.bin'
    stamp = time.strftime('%Y%m%d-%H%M%S') + '-' + uuid.uuid4().hex
    out = package / ('run-' + stamp)
    command = [sys.executable, '-B', str(RUNNER), '--exe', str(exe), '--out', str(out),
               '--player-session', '--window', '--window-audio', '--save-scratch',
               '--native-index', 'direct', '--private-root', str(package.parent), '--no-retention']
    if has_save_file(current):
        if current.stat().st_size != SAVE_BYTES:
            raise DamagedSave(
                'Your save file is damaged or is not a game save (%d bytes instead of %d):\n%s\n'
                'It was not changed. Check for a backup here:\n%s\n'
                'If you find one, rename the damaged file, copy the newest backup next to it and name that copy '
                'current.bin.\nIf no backup exists, keep the damaged file. Check any original export.'
                % (current.stat().st_size, SAVE_BYTES, current, saves / 'backups'))
        # The runner reads saves only from inside the build folder, so each session gets a copy there.
        command += ['--save-source', str(package / ('save-in-' + stamp + '.bin'))]
    env = dict(os.environ, **SPEED)
    controls = (args.controls or data_home() / 'controls.ini').resolve()
    if args.controls and not controls.is_file():
        raise ValueError('controls file not found: ' + str(controls))
    env['IVALICE_DEV_CONTROLS'] = str(controls)
    if args.version == 'widescreen':
        env.update(WIDESCREEN)
        if args.title_art:
            if not args.title_art.is_file():
                raise ValueError('title art file not found: ' + str(args.title_art))
            env['IVALICE_DEV_TITLE_SKIN'] = str(args.title_art.resolve())
    return dict(command=command, env=env, saves=saves, package=package, current=current, out=out, exe=exe,
                controls=controls)


def describe(p, version):
    print('Project Ivalice playtest build (%s)' % version)
    print('Game: ' + str(p['exe']))
    print('Save: ' + (str(p['current']) if '--save-source' in p['command'] else 'none yet - a new game starts'))
    print('Controls: ' + str(p['controls']) + ('' if p['controls'].is_file() else ' (written on the first run)'))
    print('\n' + CONTROLS + '\n')


def finish(p, code):
    produced = p['out'] / 'save-memory.bin'
    before = p['current'].read_bytes() if has_save_file(p['current']) else None
    out = produced.read_bytes() if has_save_file(produced) else None
    decision = commit_decision(p['start_digest'], before, out)
    # A different window may have changed the main save. Only the verified starting
    # copy can tell us whether this window finished writing its own progress.
    filling_empty = decision == 'promote' and (before is None or blank(before) or holds_no_save(before))
    if (decision == 'conflict' or filling_empty) and not_finished(p['out'], p['start_digest'], out):
        decision = 'interrupted'
    if code:
        print('The game program ended with an error (code %s).' % code)
    if decision == 'conflict':
        kept = keep_for_review(p['saves'], out)
        print('The main save changed while you were playing, so it was not replaced. '
              'The progress of this session is in the review folder: ' + str(kept))
        return REVIEW_EXIT
    if decision == 'promote':
        # The save started from the current one and is complete: keep it even after an error.
        replace_current(p['saves'], p['current'], out)
        print('Saved progress kept for next time.' + previous_save_note(before))
        return KEPT_EXIT if code else 0
    if decision == 'interrupted' and before is None:
        print('The save was interrupted. No main save was created.')
    else:
        print('Your save was not changed (%s).' % decision)
    return 1 if code in (REVIEW_EXIT, BLOCKED_EXIT, KEPT_EXIT, DAMAGED_EXIT) else code


def wait_for_game(lock):
    """The helper has ended. If the game window is still open, wait: its save is not final yet."""
    for turn in range(10 ** 9):
        held = hold_session(lock)
        if held is not None:
            release_session(held)
            return
        if turn == 10:
            print('The game window is still open; waiting for it to close.')
        time.sleep(0.2)


def blocked(saves, error):
    """The save folder refused a write (read-only file, full disk, permissions)."""
    print('Could not write to the save folder %s (%s).\n'
          'Keep the game folder. After fixing the problem, start the game again to check for recoverable saves. '
          'First check that the disk is not full and that '
          'you are allowed to change files in the save folder.' % (saves, error), file=sys.stderr)
    return BLOCKED_EXIT


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', type=Path, required=True, help='folder written by tools/build_from_rom.py')
    ap.add_argument('--version', choices=('widescreen', 'standard'), default='widescreen')
    ap.add_argument('--saves', type=Path, help='save folder (default: your user data folder)')
    ap.add_argument('--title-art', type=Path, help='optional widescreen title artwork file (none is included)')
    ap.add_argument('--controls', type=Path, help='controls file (default: controls.ini in your user data folder)')
    ap.add_argument('--check', action='store_true', help='show what would run, without starting the game')
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            # Into a log file: keep every line even if the session is ended by force, and never
            # fail on a folder name that the system's code page cannot show.
            stream.reconfigure(line_buffering=True, errors='backslashreplace')
    try:
        # Before anything else: keep the progress of a session that did not close normally.
        package = find_exe(args.build.resolve()).parent.parent
        saves = (args.saves or data_home() / 'saves').resolve()
        if args.check:
            recovered = recover(package, saves, saves / 'current.bin', apply=False)
        else:
            try:
                with save_transaction(saves):
                    recovered = recover(package, saves, saves / 'current.bin')
            except OSError as error:
                return blocked(saves, error)
        if recovered:
            print(recovered)
        waiting = len(list((saves / 'review').glob('*.bin')))
        if waiting:
            print('Note: the review folder holds %d save(s) with other progress: %s' % (waiting, saves / 'review'))
        p = plan(args)
        p['env'].pop('IVALICE_DEV_START_NOTICE', None)
        if recovered and not args.check:
            # Also shown for a few seconds in the game window, like "State saved".
            notice = RECOVERED_NOTICE
            if 'review folder' in recovered:
                kept = any(line.startswith(RECOVERED_PREFIX) for line in recovered.splitlines())
                notice = MIXED_NOTICE if kept else REVIEW_NOTICE
            p['env']['IVALICE_DEV_START_NOTICE'] = notice
    except DamagedSave as error:
        print(str(error), file=sys.stderr)
        return DAMAGED_EXIT
    except (OSError, ValueError) as error:
        print('Cannot start: ' + str(error), file=sys.stderr)
        return 1
    describe(p, args.version)
    if args.check:
        print('Check only: nothing was started.')
        return 0
    p['saves'].mkdir(parents=True, exist_ok=True)
    try:
        if ensure_controls(p['controls']):
            print('Wrote the default controls file (edit it to change buttons): ' + str(p['controls']))
    except OSError as error:
        print('Could not write the controls file (' + str(error) + '); using the built-in controls.')
    finished_runs = sorted(old for old in p['package'].glob('run-*')
                           if re.fullmatch(r'run-[0-9]{8}-[0-9]{6}(?:-[a-f0-9]{32})?', old.name)
                           and old.is_dir() and not old.is_symlink()
                           and old.resolve().parent == p['package'].resolve()
                           and can_prune_run(p['package'], old))
    for old in finished_runs[:max(0, len(finished_runs) - KEEP_RUNS)]:
        try:
            shutil.rmtree(old)
        except OSError:
            pass  # already removed by another launcher, or a file in it is open: try again next time
    staged = p['package'] / ('save-in-' + p['out'].name[len('run-'):] + '.bin')
    lock = marker_path(p['package'], p['out']).with_suffix('.lock')
    held = None
    try:
        with save_transaction(p['saves']):
            exists = has_save_file(p['current'])
            if exists != ('--save-source' in p['command']):
                print('The save changed during startup. Please launch again.')
                return 1
            held = hold_session(lock)
            if exists:
                shutil.copyfile(p['current'], staged)  # the bytes only, not a read-only flag
            p['start_digest'] = digest(staged) if exists else None
            marker = write_marker(p['package'], p['out'], p['current'], p['start_digest'])
    except OSError as error:
        if held is not None:
            release_session(held)
        discard(staged)
        discard(lock)
        return blocked(p['saves'], error)
    try:
        code = subprocess.run(p['command'], env=lock_environment(p['env'], held), check=False,
                              **lock_options(held)).returncode
    finally:
        release_session(held)
        discard(staged)
    try:
        wait_for_game(lock)
        with save_transaction(p['saves']):
            result = finish(p, code)
            retire(marker)  # only after handling this session's output
    except OSError as error:
        return blocked(p['saves'], error)  # the marker stays: the next start picks the progress up
    return result


if __name__ == '__main__':
    sys.exit(main())
