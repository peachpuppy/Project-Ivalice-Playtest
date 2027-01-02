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
import errno
import hashlib
import json
import os
import queue
import re
import shutil
import stat
import subprocess
import sys
import threading
import time
import uuid
from contextlib import contextmanager
from pathlib import Path, PurePosixPath

from ffta2_save_commit import (has_damaged_list, has_lost_last_save, holds_no_save, is_interrupted_first_save,
                               is_whole_save, only_uncommitted_changes)

HERE = Path(__file__).resolve().parent
RUNNER = HERE / 'run_dev_boot.py'
KEEP_BACKUPS = 20
KEEP_RUNS = 5
# The folders beside the game may take this long to answer, all together. A window that closes meanwhile waits for the
# save folder, on Windows about ten seconds (save_transaction): stay well below that.
NEIGHBOUR_SECONDS = 5
ASKING_THREADS = 32  # more than anybody has dead links beside the game; one for each folder would cost time
SAVE_BYTES = 65536
SESSION_RECORD = 'session.json'  # in the folder of a session that is over; until then it is a marker beside the folder
# Older launchers sometimes kept a blank chip instead of leaving the profile empty.
EMPTY_STARTS = (None, hashlib.sha256(bytes(SAVE_BYTES)).hexdigest(), hashlib.sha256(b'\xff' * SAVE_BYTES).hexdigest())
# Exit codes that the Windows launcher (tools/launcher/ivalice_launcher.c) explains in its message box.
REVIEW_EXIT = 3   # this session's save was put in the review folder
BLOCKED_EXIT = 4  # the save folder could not be written; the progress waits for the next start
KEPT_EXIT = 5     # the game program reported an error, but this session's save was kept as usual
DAMAGED_EXIT = 6  # current.bin is not a complete game save; the game was not started
LOCKED_EXIT = 7   # this account may not use the game folder; nothing was started or changed
UNREAD_EXIT = 8   # a file of an earlier session could not be opened; it may hold progress, so no game was started
SETUP_EXIT = 9    # Windows Setup left files behind without a player
TRADE_EXIT = 10   # the game stopped in Trade, whose wireless part is missing
# The wireless library of the second processor. Most of it is not translated yet.
WIRELESS_CODE = ((0x027E086C, 0x027F4D00), (0x037F92DC, 0x037FAEBC))
RECOVERED_NOTICE = "Recovered your save after an unexpected close."
RECOVERED_PREFIX = 'Recovered progress from '
# Shown when a dead session's save could not simply be taken over because newer progress exists.
REVIEW_NOTICE = ("A session that didn't close normally had other progress. "
                 "It was put in the review folder next to your save; your current save was not changed.")
DAMAGED_NOTICE = ("The save of a session that didn't close normally is damaged. "
                  "Your current save was not changed.")
MISSING_NOTICE = ('Your save was not found, so a new game starts. '
                  'Copies of earlier saves are in the %s.')
LAST_SAVE_NOTICE = ('Your last save is damaged, so the game goes back to the time before it. '
                    'There is a whole copy of it in the %s.')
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
    'IVALICE_DEV_WIDE_BACKDROP': '1', 'IVALICE_DEV_WIDE_TERRAIN': '1',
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
# a comment. Invalid lines are logged and ignored. The last valid assignment
# for each button wins. Without one, the button keeps its default.
#
# DS buttons: A B X Y L R Start Select Up Down Left Right
#
# Keyboard keys:
#   A-H, K-Z, 0-9, F1, F3-F9, F12, Up, Down, Left, Right, Enter, Space, Backspace,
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
#   Tab (fast-forward), I (both DS screens), J (objective panel or Clan page),
#   F11 (full screen), F2, F10 and Alt.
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


def is_game_program(path):
    """False only when there is none. is_file() can also say False when this account may not open the folder."""
    try:
        return stat.S_ISREG(path.stat().st_mode)
    except (FileNotFoundError, NotADirectoryError):
        return False


class IncompleteSetup(ValueError):
    """The Windows package needs a fresh extraction if Setup stopped."""


def find_exe(build, *, windows=os.name == 'nt'):
    """The newest native build under BUILD/DevBoot/startup-*/native-build-*/."""
    name = 'ivalice_dev_boot.exe' if windows else 'ivalice_dev_boot'
    found = [d / name for d in sorted((build / 'DevBoot').glob('startup-*/native-build-*')) if is_game_program(d / name)]
    if not found:
        if windows and build.name.casefold() == 'build':
            root = build.parent
            # Setup refuses existing output. It can stop before creating build/.
            leftovers = ('tools/llvm-mingw', 'setup-output.txt', 'setup-errors.txt', 'setup-log.txt',
                         'Project Ivalice (Standard).exe', 'Project Ivalice (Widescreen).exe',
                         'setup-in-progress.lock')
            if os.path.lexists(build) or any(os.path.lexists(root / name) for name in leftovers):
                raise IncompleteSetup(
                    'The game program is missing. If Setup is open, let it finish. '
                    'If it has stopped, keep this folder for recovery. Extract the full ZIP '
                    'into a new writable folder and run Setup.cmd there.')
        raise ValueError('The game has not been built yet. Run %s first.' % ('Setup.cmd' if windows else './setup.sh'))
    return found[-1]


def require_access(exe):
    """Raise PermissionError if this account may not use the game folder, for example because Setup ran as another user.

    Every session writes its records into the folder above the game program. Without this question a refusal there
    would be reported as a problem with the save folder."""
    with exe.open('rb'):
        pass
    # A move can drop the execute bit or put the game on a noexec filesystem.
    # Reject it before processing any session left by the previous installation.
    if sys.platform == 'linux' and not os.access(exe, os.X_OK):
        raise PermissionError(errno.EACCES, 'The game program cannot be executed here', str(exe))
    probe = exe.parent.parent / ('.access-' + uuid.uuid4().hex)
    try:
        probe.touch(exist_ok=False)
    except PermissionError:
        raise
    except OSError:
        return  # such as a full disk: the save steps have their own advice for that
    discard(probe)


def read_file(path):
    """path.read_bytes(), but the error always names the file. Python leaves the name out when the file opens and only
    reading it fails, as with a bad disk or a cloud folder without a connection. The advice depends on the folder."""
    try:
        return path.read_bytes()
    except OSError as error:
        if error.filename is None:
            error.filename = str(path)
        raise


def digest(path):
    return hashlib.sha256(read_file(path)).hexdigest()


def has_save_file(path):
    """Only a missing file is safe to treat as absent. is_file() can hide access and disk errors."""
    try:
        mode = path.stat().st_mode
    except FileNotFoundError:
        return False
    if not stat.S_ISREG(mode):
        raise OSError(errno.EINVAL, 'Expected a regular file', str(path))
    return True


def allow_changes(path):
    """Take the read-only mark off one of the launcher's own files. A folder that was copied from a read-only disc, or
    marked read-only in its properties, has it on every file, and one such file would stop each later start."""
    try:
        if not os.access(path, os.W_OK):
            path.chmod(path.stat().st_mode | stat.S_IWRITE)
    except OSError:
        pass  # missing, or this account may not change it: whoever opens the file reports that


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
            discard(old.with_suffix('.txt'))  # the note of copy_to_backups, if there is one
        except OSError:
            pass  # read-only or in use; it is tried again after the next save


@contextmanager
def save_transaction(saves):
    """Serialize only reading or committing progress. The OS releases a held lock on exit."""
    saves.mkdir(parents=True, exist_ok=True)
    allow_changes(saves / '.save.lock')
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
    if current is not None and is_whole_save(current) and not is_whole_save(output):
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
    if has_lost_last_save(output, current):
        return 'invalid'  # the current save is newer than what the game would still find in this one
    return 'promote'


def settle(path):
    """Bring the new name of this file to the disk now. The session record is deleted next, and the game can be on
    another disk than the save. After a power loss only the deletion could be left, and nobody would look for the save."""
    try:
        if os.name == 'nt':
            with path.open('r+b') as f:
                os.fsync(f.fileno())
        else:
            folder = os.open(path.parent, os.O_RDONLY)
            try:
                os.fsync(folder)
            finally:
                os.close(folder)
    except OSError:
        pass  # not every file system can do this; the file itself is complete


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
            settle(target)
            return target
    finally:
        tmp.unlink(missing_ok=True)
    raise OSError('No free backup filename')


def holds_same(path, data):
    """Whether this copy can be opened and holds these bytes. One that stays shut, as on a bad sector, protects nothing:
    a new copy is made then. It must not stop every later start and save."""
    try:
        return path.read_bytes() == data
    except OSError:
        return False


def copy_of(folder, data):
    """Only a review copy is safe if review and backups lead to the same folder."""
    if folder.is_dir():
        for path in sorted(folder.glob('review-*.bin')):
            # A link to a rotating backup can lose its target during this same recovery.
            info = path.lstat()
            if stat.S_ISREG(info.st_mode) and info.st_size == len(data) and holds_same(path, data):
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
    return any(holds_same(path, data) for path in history[first:])


def keep_for_review(saves, data):
    """Keep other progress next to the save, once. Returns the copy."""
    return copy_of(saves / 'review', data) or preserve_copy(saves / 'review', data, 'review-')


def backup_before_replace(backups, prior):
    """Reuse a copy made by an earlier failed attempt to replace current.bin."""
    made = backup_files(backups)
    if made and holds_same(made[-1], prior):
        return made[-1]
    # After a clock rollback, check only the newest copy at or before now.
    # A restored save matching older history still needs a fresh backup.
    now = 'save-' + time.strftime('%Y%m%d-%H%M%S')
    if made and made[-1].name[:20] > now:
        candidate = next((path for path in reversed(made) if path.name[:20] <= now), None)
        if candidate is not None and holds_same(candidate, prior):
            return candidate
    return preserve_copy(backups, prior, 'save-')


def replace_current(saves, current, data, recovery=None):
    """Publish exactly the bytes that passed validation, preserving the prior save."""
    backups = saves / 'backups'
    backups.mkdir(parents=True, exist_ok=True)
    kept = None
    if has_save_file(current):
        prior = current.read_bytes()
        kept = backup_before_replace(backups, prior)
        allow_changes(current)
    tmp = saves / ('.saving-' + uuid.uuid4().hex)
    try:
        with tmp.open('xb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        if recovery is not None:
            previous, next_record = recovery
            write_recovery_record(current, next_record)
        try:
            os.replace(tmp, current)
        except OSError:
            if recovery is not None:
                write_recovery_record(current, previous)
            raise
        settle(current)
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
    """Only delete a finished run when both its marker and its location can be checked."""
    try:
        marker_path(package, run).lstat()
        return False
    except FileNotFoundError:
        pass
    except OSError:
        return False
    try:
        return stat.S_ISDIR(run.lstat().st_mode) and run.resolve().parent == package.resolve()
    except (OSError, RuntimeError):
        return False


def was_named_as_damaged(run):
    """Whether the launcher said that the save of this session is damaged and named the file in this folder.

    The player may look for it much later, and nothing else is left of what was saved in that session."""
    try:
        start = (run / 'save-source.bin').read_bytes()
        output = (run / 'save-memory.bin').read_bytes()
    except OSError:
        return False
    source = hashlib.sha256(start).hexdigest()
    return source not in EMPTY_STARTS and commit_decision(source, start, output) == 'invalid'


def remove_old_runs(package, needed=None):
    """Keep the folders of the newest sessions, and `needed`, which this start has just named to the player."""
    try:
        finished_runs = sorted(old for old in package.glob('run-*')
                               if re.fullmatch(r'run-[0-9]{8}-[0-9]{6}(?:-[a-f0-9]{32})?', old.name)
                               and can_prune_run(package, old))
    except OSError:
        return  # housekeeping must not stop the game
    surplus = finished_runs[:max(0, len(finished_runs) - KEEP_RUNS)]
    damaged = [old for old in surplus if was_named_as_damaged(old)]
    for old in surplus:
        if old == needed or old in damaged[-KEEP_RUNS:]:
            continue  # a limit for the damaged ones as well, or a bad disk would fill up
        try:
            shutil.rmtree(old)
        except OSError:
            pass  # already removed by another launcher, or a file in it is open: try again next time


def profile_key(current):
    """Bind new recovery records to a save directory without recording its path."""
    return hashlib.sha256(os.fsencode(os.path.normcase(str(current.resolve())))).hexdigest()


def recovery_file(current):
    return current.with_name('.recovery-' + profile_key(current) + '.json')


def receipt_info(path):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    # Do not follow a link, or clear a Windows read-only mark shared with another file.
    if (not stat.S_ISREG(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or info.st_size > 256 or info.st_nlink != 1):
        raise OSError(errno.EINVAL, 'Expected a small regular recovery record', str(path))
    return info


def recovery_record(current):
    """The last recovery seen by sessions of this profile, including those in other installations."""
    path = recovery_file(current)
    info = receipt_info(path)
    if info is None:
        return 0, 0, False
    with path.open('rb') as stream:
        raw = stream.read(info.st_size + 1)
    if len(raw) != info.st_size or not os.path.samestat(info, path.lstat()):
        raise OSError(errno.EINVAL, 'Recovery record changed while reading', str(path))
    try:
        # Reject extra or repeated keys, in particular a second generation number.
        data = json.loads(raw, object_pairs_hook=lambda pairs: dict(pairs) if len(dict(pairs)) == len(pairs) else None)
        generation, started = data['generation'], data['started_ns']
        pending = data.get('legacy_pending', False)
        if (type(generation) is int and type(started) is int and type(pending) is bool
                and not data.keys() - {'generation', 'started_ns', 'legacy_pending'}
                and ((generation == 0 and started == 0 and not pending) or (generation > 0 and started >= 0))):
            return generation, started, pending
    except (KeyError, TypeError, ValueError):
        pass
    raise OSError(errno.EINVAL, 'Unreadable recovery record', str(path))


def write_recovery_record(current, record):
    """Write before replacing current. After a crash between writes, keep uncertain progress in review/."""
    generation, started, pending = record
    data = {'generation': generation, 'started_ns': started}
    if pending:
        data['legacy_pending'] = True
    tmp = current.with_name('.saving-' + uuid.uuid4().hex)
    try:
        with tmp.open('x', encoding='utf-8') as out:
            json.dump(data, out)
            out.flush()
            os.fsync(out.fileno())
        path = recovery_file(current)
        info = receipt_info(path)
        if getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_READONLY:
            allow_changes(path)
        os.replace(tmp, path)
    finally:
        discard(tmp)


def write_marker(package, out, current, source_hash):
    data = {'run': out.name, 'pid': os.getpid(), 'started': time.strftime('%Y-%m-%d %H:%M:%S'),
            'started_ns': time.time_ns(), 'source_sha256': source_hash, 'profile': profile_key(current),
            'generation': recovery_record(current)[0]}
    path = marker_path(package, out)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data), encoding='utf-8')
    os.replace(tmp, path)
    return path


def recorded_profile(run):
    """The profile_key of the save folder that this session used, or None if its folder does not say so: v0.4.9 and
    older deleted the record at the end of the session, and a record can be damaged."""
    for record in (run / SESSION_RECORD, marker_path(run.parent, run)):
        try:
            return json.loads(record.read_text(encoding='utf-8'))['profile']
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return None


# Every session holds session-STAMP.lock open. The launcher, its helper and the game program share
# that one open file, so the operating system frees it only when the last of them has ended, and
# always frees it after a crash or power loss. (A process number can be reused by another program.)
def hold_session(path, only_to_look=False):
    """Open and lock this session's file. Returns a handle for release_session, or None if in use.

    `only_to_look` neither creates nor writes it, so a read-only mark does not matter."""
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                                       wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        # Read and write access, created if missing; or read access to a file that is there. Shared with nobody.
        access, creation = (0x80000000, 3) if only_to_look else (0xC0000000, 4)
        handle = kernel.CreateFileW(str(path), access, 0, None, creation, 0x80, None)
        if handle in (None, ctypes.c_void_p(-1).value):
            code = ctypes.get_last_error()
            if code == 32:  # ERROR_SHARING_VIOLATION
                return None
            raise OSError(None, ctypes.FormatError(code).rstrip('. \r\n'), str(path), code)
        return handle
    import fcntl
    fd = os.open(str(path), os.O_RDONLY if only_to_look else os.O_RDWR | os.O_CREAT, 0o600)
    try:
        # On a network drive, only a file that is open for writing can have the exclusive lock.
        fcntl.flock(fd, (fcntl.LOCK_SH if only_to_look else fcntl.LOCK_EX) | fcntl.LOCK_NB)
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
    try:
        held = hold_session(lock, only_to_look=True)  # also for --check, which must not change anything
    except FileNotFoundError:
        return False  # that session ended a moment ago, and its launcher has just removed the file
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


def read_marker(path, run):
    """What a session wrote down about itself.

    A damaged record must not hide the progress in its folder. The copy of the save that the session started from tells
    whether it belongs to the save that is current now. Without that copy the progress can only go to the review folder."""
    try:
        return json.loads(read_file(path).decode('utf-8'))
    except ValueError:
        begin = run / 'save-source.bin'
        known = not begin.is_symlink() and has_save_file(begin)
        return {'run': run.name, 'source_sha256': digest(begin) if known else 'not known'}


def recovery_sessions(package, current, own=True):
    """List closed sessions for this profile. In another installation (own=False) the record must name
    the profile: nothing else tells whose progress it is."""
    sessions = []
    # A skipped session can change which save wins on the next launch.
    # Unlike glob(), iterdir() reports directory read errors to the launcher.
    markers = (path for path in package.iterdir() if path.match('session-*.json'))
    for path in markers:
        name = 'run-' + path.stem[len('session-'):]
        stamp = re.fullmatch(r'run-([0-9]{8}-[0-9]{6})(?:-[a-f0-9]{32})?', name)
        if not stamp:
            continue
        try:
            # A directory can raise PermissionError on Windows. Opening a pipe can wait forever.
            # Check the entry itself and let access errors on a possible marker stop recovery.
            info = path.lstat()
            if not stat.S_ISREG(info.st_mode):
                continue
            run = package / name
            data = read_marker(path, run)
            if data['run'] != name or 'source_sha256' not in data:
                continue
            if data.get('profile', profile_key(current) if own else None) != profile_key(current):
                continue
            if run.is_symlink() or run.resolve().parent != package.resolve():
                continue
        except (FileNotFoundError, IsADirectoryError, ValueError, KeyError, TypeError, RuntimeError):
            continue
        if session_open(path, data):
            continue  # another window of the game is open right now
        started = data.get('started_ns')
        legacy = type(started) is not int or started <= 0
        if legacy:
            started = info.st_mtime_ns
        order = stamp.group(1), started, path.name
        sessions.append((order, path, run, data['source_sha256'], legacy, data.get('generation')))
    return sessions


def newest_first(sessions):
    all_recorded = not any(session[4] for session in sessions)

    def order_key(session):
        # Local folder times can run backwards. Use recorded starts when all are known.
        # With older markers, keep the previous ordering and break same-second ties as before.
        stamp, started, name = session[0]
        return (started, stamp, name) if all_recorded else session[0]

    return sorted(sessions, key=order_key, reverse=True)


def recover(package, saves, current, apply=True, own=True, fallback=None, neighbours=()):
    """Handle every session that ended without finish(). The newest one that started from the
    save that is still current and holds a different, complete save becomes the current save.
    Other new progress of this save folder goes to review/. Returns a message, or None."""
    baseline = current.read_bytes() if has_save_file(current) else None
    now = None if baseline is None else hashlib.sha256(baseline).hexdigest()
    generation, last_start, legacy_pending = recovery_record(current)
    pending = None
    messages = []
    incomplete = False

    @contextmanager
    def check_folder(folder):
        nonlocal incomplete
        try:
            yield
        except OSError as error:
            if folder == package or not is_in_folder(error, folder):
                raise
            incomplete = True
            print('Could not check another installation for progress. Keep that folder: %s (%s)' % (folder, error))

    def collect(sessions, local):
        nonlocal pending
        # Removing the last legacy marker changes the sort order on retry. Keep it
        # until only the chosen save can still be promoted, even if a read fails.
        legacy_markers = []
        for order, path, run, source, legacy, observed in newest_first(sessions):
            with check_folder(path.parent):
                produced = run / 'save-memory.bin'
                if produced.is_symlink():
                    continue
                # The session is closed. An unreadable result must wait for a retry.
                save = read_file(produced) if has_save_file(produced) else None
                decision = commit_decision(source, baseline, save, closing=False)
                # The source bytes can match again after a recovery or a deliberate rollback.
                # An unseen installation may still hold a session from before that recovery.
                started = 0 if legacy else order[1]
                if observed is None:
                    # Preserve the launcher's local fallback for damaged or pre-upgrade records.
                    # A different installation must be able to show a later recorded start.
                    eligible = (not generation or (local and legacy and not legacy_pending)
                                or (last_start and started > last_start))
                else:
                    eligible = type(observed) is int and observed == generation
                if decision == 'promote' and not eligible:
                    decision = 'conflict'
                # A neighbouring install's unchanged save is a last resort. Do not let it
                # take priority over changed progress discovered in a later folder.
                if (apply and not local and fallback is not None and not fallback
                        and decision == 'unchanged' and baseline is not None and len(baseline) == SAVE_BYTES
                        and damaged_chip(baseline) and not holds_no_save(baseline) and is_whole_save(save)):
                    fallback.append((path, save))
                    continue  # Keep the marker until the copy is safe or a better one exists.
                if pending is not None and decision in ('promote', 'conflict'):
                    decision = 'unchanged' if save == pending[1] else 'conflict'
                if decision == 'conflict' and not_finished(run, source, save):
                    decision = 'interrupted'
                if decision == 'invalid' and source not in EMPTY_STARTS and source == now:
                    messages.append('The save of a session that did not close normally is damaged. '
                                    'Your current save was not changed. The damaged file is ' + str(produced))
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
                    messages.append('A session that did not close normally (%s) had other progress. '
                                    'Separate copy in the review folder: %s' % (run.name, kept))
                if decision != 'promote':
                    if apply:
                        if not local and not eligible:
                            # An old generation can never win on retry, even if its folder is read-only.
                            retire_neighbour(path)
                        elif legacy:
                            legacy_markers.append(path)
                        else:
                            retire(path)
                    continue
                pending = path, save, run.name, started
        for marker in legacy_markers:
            with check_folder(marker.parent):
                retire(marker)

    # Compare every installation with the original save. Publishing early can make
    # an older session look like the next step after the one we just recovered.
    collect(recovery_sessions(package, current, own), own)
    others = []
    for other in neighbours:
        with check_folder(other):
            others.extend(recovery_sessions(other, current, False))
    collect(others, False)

    if pending is not None:
        path, save, name, started = pending
        latest = current.read_bytes() if has_save_file(current) else None
        # Our own session comes before all others. Once it is recorded as recovered, a marker that stays in another
        # installation cannot win any more. Without this, one old folder of another account, which the launcher itself
        # asks the player to keep, would stop every recovery from now on.
        own_recorded = path.parent == package and started
        if (incomplete and not own_recorded) or latest != baseline:
            # A remaining marker could become eligible on retry. Leave its
            # starting point alone and preserve the chosen progress separately.
            if apply:
                kept = keep_for_review(saves, save)
                messages.append('Recovery deferred. Separate copy in the review folder: %s' % kept)
            else:
                messages.append('Recovery deferred. Progress will be kept in the review folder.')
        elif not apply:
            messages.append('A session that did not close normally (%s) has newer progress; it will be kept.' % name)
        else:
            previous = generation, last_start, legacy_pending
            next_start = max(last_start, started) if started and (not generation or last_start) else 0
            # A pre-upgrade session has no generation or usable start time. Until its marker
            # is gone, even a local record may be that same session on a later launch.
            next_record = generation + 1, next_start, legacy_pending or not started
            replace_current(saves, current, save, recovery=(previous, next_record))
            if path.parent == package:
                retire(path)
                retired = True
            else:
                retired = retire_neighbour(path)
            if retired and not started and not legacy_pending:
                try:
                    write_recovery_record(current, (generation + 1, next_start, False))
                except OSError as error:
                    print('Recovered progress. Older sessions may need review: %s' % error)
            message = RECOVERED_PREFIX + name + ' after an unexpected close.'
            messages.append(message + previous_save_note(baseline))
    return '\n'.join(messages) or None


def answers_in_time(question, places, seconds):
    """{place: question(place)} for every place that answers within this time, all together.

    Nothing can interrupt a question to a network drive that is gone. So threads ask, and one that gets no answer is left
    behind while the others go on. Only ask what changes nothing."""
    waiting, answers = queue.Queue(), queue.Queue()
    for place in places:
        waiting.put(place)

    def ask():
        while True:
            try:
                place = waiting.get_nowait()
            except queue.Empty:
                return
            answers.put((place, question(place)))

    for _ in range(min(ASKING_THREADS, len(places))):
        threading.Thread(target=ask, daemon=True).start()
    given = {}
    deadline = time.monotonic() + seconds
    while len(given) < len(places):
        try:
            place, answer = answers.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            break
        given[place] = answer
    return given


def holds_a_game(place):
    return os.path.isdir(os.path.join(place, 'DevBoot'))


def other_packages(build):
    """The game folders of other installations beside this one, such as the version before an update.

    Setup always wants a new folder. Players unpack the archives side by side, so another installation is a neighbour of
    this one, or lies in a neighbour under the same folder name (Windows unpacks each ZIP into a folder of its own).

    A neighbour can be a link to a network drive that is gone. Only the question whether a game is in there has a time
    limit. Nothing in a skipped folder changes, so the next start finds its progress. Once a game is found, its progress
    is read and taken over without a limit: stopped halfway, it could come back while the game is running."""
    root = build.parent
    neighbours = {}
    for parent, inside in ((root.parent, '.'), (root.parent.parent, root.name)):
        try:
            with os.scandir(parent) as entries:
                for neighbour in sorted(entry.path for entry in entries if not entry.is_file(follow_symlinks=False)):
                    neighbours[os.path.join(neighbour, inside, build.name)] = neighbour
        except OSError:
            continue
    found = answers_in_time(holds_a_game, neighbours, NEIGHBOUR_SECONDS)
    for silent in dict.fromkeys(neighbours[place] for place in neighbours if place not in found):
        print('This folder did not answer, so it was not checked for progress of another installation. '
              'If the game is in there, keep it: ' + silent)
    places = dict.fromkeys(Path(place).resolve() for place in neighbours if found.get(place))
    places.pop(build, None)
    return [package for place in places for package in sorted((place / 'DevBoot').glob('startup-*'))]


def retire_neighbour(marker):
    # A read-only installation can keep its marker once its progress is safe.
    try:
        retire(marker)
        return True
    except OSError as error:
        if not is_in_folder(error, marker.parent):
            raise
        print('Could not retire the old session record. Keep that folder: %s (%s)' % (marker.parent, error))
        return False


def recover_everywhere(build, package, saves, current, apply=True):
    """Prefer this installation, then the newest eligible session among all neighbours."""
    fallback = []
    neighbours = other_packages(build)
    message = recover(package, saves, current, apply, fallback=fallback, neighbours=neighbours)
    if fallback:
        marker, data = fallback[0]
        if (has_save_file(current) and is_damaged(current) and not has_whole_backup(saves)
                and not any(holds_whole_save(p) for p in (saves / 'review').glob('review-*.bin'))):
            keep_for_review(saves, data)
        retire_neighbour(marker)
    return message


def retire(marker):
    """Forget a session once its save is handled, with the scratch copy it started from. Its folder stays for a while
    and gets the record, which tells whose save is in there."""
    allow_changes(marker)
    run = marker.with_name('run-' + marker.stem[len('session-'):])
    try:
        shutil.copyfile(marker, run / SESSION_RECORD)
    except OSError:
        pass  # another launcher was faster, or the session never got a folder
    staged = marker.with_name('save-in-' + marker.stem[len('session-'):] + '.bin')
    if not staged.is_symlink():
        discard(staged)
    try:
        # Another launcher can recover this session between releasing the lock and closing.
        marker.unlink(missing_ok=True)
    except OSError:
        # Its save is safe already. Empty the record, or it could undo a backup restored later.
        marker.write_text('{}', encoding='utf-8')
    lock = marker.with_suffix('.lock')
    allow_changes(lock)
    discard(lock)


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
    data = read_file(begin)
    return hashlib.sha256(data).hexdigest() == source and only_uncommitted_changes(data, save)


class DamagedSave(ValueError):
    pass


UNTOUCHED_CHIP = b'\xff' * SAVE_BYTES  # v0.4.6 kept one as current.bin for a new game: not damage


def holds_whole_save(path):
    """Whether this copy can be opened and holds a save."""
    try:
        data = path.read_bytes()
    except OSError:
        return False  # it says nothing about the other copies
    return is_whole_save(data) and not holds_no_save(data)


def has_whole_backup(saves):
    folder = saves / 'backups'
    return folder.is_dir() and any(holds_whole_save(path) for path in reversed(backup_files(folder)))


def suggested_copy(folder):
    """Suggest a regular, readable copy, without changing what can block or recover a save."""
    prefix = 'save-' if folder.name == 'backups' else 'review-'
    pattern = re.compile(re.escape(prefix) + r'(\d{8}-\d{6})(?:-(\d{6}))?\.bin', re.ASCII)
    try:
        candidates = [(match.groups(''), path) for path in folder.iterdir()
                      if (match := pattern.fullmatch(path.name))]
    except OSError:
        return None
    for _, path in sorted(candidates, reverse=True):
        try:
            info = path.lstat()
            if not stat.S_ISREG(info.st_mode) or info.st_size != SAVE_BYTES:
                continue
            data = path.read_bytes()
        except OSError:
            continue
        if is_whole_save(data) and not holds_no_save(data) and not is_interrupted_first_save(data):
            return path
    return None

def copies_of_lost_save(p):
    """The folders with whole saves when a new game is about to start although there was a save once, else none.
    Nobody should have to guess where it went."""
    if '--save-source' in p['command']:
        return []
    review = p['saves'] / 'review'
    try:
        found = ['backups'] if has_whole_backup(p['saves']) else []
        if any(holds_whole_save(path) for path in review.glob('review-*.bin')):
            found.append('review')
        return found
    except OSError:
        return []  # a note is no reason to stop the start


def missing_notice(folders):
    return MISSING_NOTICE % (' and '.join(folders) + (' folders' if len(folders) > 1 else ' folder'))


def session_saves(package, current):
    """The saves in the folders of the last sessions, newest first, without those that belong to another save folder.

    A folder that does not say whose save it holds counts. Most players have one save folder, and the save in there may
    be their only whole one. origin_caution() has the words for the others."""
    own = profile_key(current)
    return [path for path in sorted(package.glob('run-*/save-memory.bin'), reverse=True)
            if recorded_profile(path.parent) in (own, None)]


def origin_caution(package, path):
    """What to add when a save is named that may belong to another save folder, else ''."""
    run = path.parent
    if run.parent != package or recorded_profile(run) is not None:
        return ''
    return ('\nThe session that it comes from (%s) did not record its save folder. '
            'If you use more than one save folder (--saves), check in the game that this is the right save.' % run.name)


def copy_to_backups(saves, path, caution):
    """Copy the save of an earlier session into the backups, where players look for it. Returns the copy."""
    backup = preserve_copy(saves / 'backups', path.read_bytes(), 'save-')
    if caution:
        # The message box of the launcher names only the folder, so the caution must be in there too.
        backup.with_suffix('.txt').write_text(backup.name + ':' + caution + '\n', encoding='utf-8')
    return backup


def saves_to_compare(p):
    """The copies that the launcher made, and the saves of the last sessions, which stay in their folders for a while."""
    backups = p['saves'] / 'backups'
    copies = backup_files(backups)[::-1] if backups.is_dir() else []
    copies += sorted((p['saves'] / 'review').glob('review-*.bin'), reverse=True)
    return copies + session_saves(p['package'], p['current'])


def copy_with_last_save(p):
    """A copy that still has the last save when the current one has lost it, else None."""
    if '--save-source' not in p['command']:
        return None
    try:
        data = p['current'].read_bytes()
        copies = saves_to_compare(p) if has_damaged_list(data) else []
    except OSError:
        return None  # a note is no reason to stop the start
    found = {}
    for path in copies:
        try:
            copy = path.read_bytes()
        except OSError:
            continue  # it says nothing about the other copies
        if has_lost_last_save(data, copy):
            found[path] = sum(old == new for old, new in zip(copy, data))
    # Two windows can both have saved after the same save. The right copy is the one that is most like the damaged save.
    return max(found, key=found.get, default=None)


def keep_last_save(p, copy, caution):
    """Bring a copy that is only in the folder of a session to the backups. Returns the place to name.

    The game window can only show a short message. It cannot name the log, which has another name or place for a second
    window or on Linux, and nobody finds the folder of a session without it."""
    if copy.parent.parent != p['package']:
        return copy
    try:
        with save_transaction(p['saves']):
            return copy_to_backups(p['saves'], copy, caution)
    except OSError:
        return copy  # a note is no reason to stop the start


def last_save_notice(p, copy):
    folder = copy.parent
    if folder.parent == p['package']:
        return LAST_SAVE_NOTICE % ('folder %s of the game' % folder.name)
    return LAST_SAVE_NOTICE % ('%s folder next to your save' % folder.name)


def damaged_chip(data):
    return data != UNTOUCHED_CHIP and not is_whole_save(data)


def is_damaged(current):
    return current.stat().st_size != SAVE_BYTES or damaged_chip(current.read_bytes())


def add_missing_backup(current, saves, package):
    """Copy the save of the newest session into the backups if the current one is damaged and no backup is whole.

    The message about a damaged save sends the player to the backups. After the first session there are none yet, but
    the folder of that session still has the save. The damaged file itself is not touched."""
    if not has_save_file(current) or not is_damaged(current) or has_whole_backup(saves):
        return
    copies = session_saves(package, current)
    copies += sorted((saves / 'review').glob('review-*.bin'), reverse=True)
    whole = next((path for path in copies if holds_whole_save(path)), None)
    if whole:
        caution = origin_caution(package, whole)
        backup = copy_to_backups(saves, whole, caution)
        print('No backup was whole, so the save of an earlier session was copied to ' + str(backup) + caution)


def refuse_damaged(current, saves):
    """Raise DamagedSave when current.bin cannot be a save. With a damaged one the game would begin from nothing, and
    after enough new saves the last good backup would be gone. Without a good backup the game may still try it."""
    if not is_damaged(current):
        return
    size = current.stat().st_size
    if size == SAVE_BYTES and not has_whole_backup(saves):
        return
    detail = '' if size == SAVE_BYTES else ' or is not a game save (%d bytes instead of %d)' % (size, SAVE_BYTES)
    backup = suggested_copy(saves / 'backups')
    if backup:
        advice = ('Suggested backup: %s\nRead any note beside it and check the campaign before saving. '
                  'Rename the damaged file, copy that backup next to it and name the copy current.bin.' % backup)
    else:
        advice = ('Check for a backup here:\n%s\nIf no backup exists, keep the damaged file. '
                  'Check any original export.' % (saves / 'backups'))
    raise DamagedSave('Your save file is damaged%s:\n%s\nIt was not changed. %s' % (detail, current, advice))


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
        refuse_damaged(current, saves)
        # The runner reads saves only from inside the build folder, so each session gets a copy there.
        command += ['--save-source', str(package / ('save-in-' + stamp + '.bin'))]
    env = dict(os.environ, **SPEED)
    controls = (args.controls or data_home() / 'controls.ini').resolve()
    if args.controls and not controls.is_file():
        raise ValueError('controls file not found: ' + str(controls))
    env['IVALICE_DEV_CONTROLS'] = str(controls)
    game_file = build / 'ROMs' / 'FFTA2_USA.nds'
    if game_file.is_file():
        env['IVALICE_GAME_FILE'] = str(game_file)  # the player may have moved the folder since Setup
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
    print('Controls: ' + str(p['controls']) + ('' if os.path.isfile(p['controls']) else ' (written on the first run)'))
    print('\nDefault controls (the controls file above can change the bindings):')
    print(CONTROLS)
    if version == 'widescreen':
        print('L3 / J: Clan page on maps or objective panel in battle')
        print('R3 / I: show both original screens | F11: full screen')
    print()


def start_notice(recovered):
    """What the game window shows for a few seconds after a recovery, like "State saved"."""
    kept = any(line.startswith(RECOVERED_PREFIX) for line in recovered.splitlines())
    if 'review folder' in recovered:
        return MIXED_NOTICE if kept else REVIEW_NOTICE
    return RECOVERED_NOTICE if kept else DAMAGED_NOTICE


def stopped_in_trade(out):
    """Did the game stop in the wireless code of the second processor? Only Trade on the title menu starts it."""
    try:
        log = (out / 'stderr.log').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return False
    stop = re.search(r'^DEV_BOOT_STOP reason=missing native (?:code|function) cpu=1 pc=([0-9a-f]{8})\b', log, re.MULTILINE)
    return bool(stop) and any(first <= int(stop[1], 16) < end for first, end in WIRELESS_CODE)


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
        if code and stopped_in_trade(p['out']):
            return TRADE_EXIT
        return KEPT_EXIT if code else 0
    if decision == 'invalid' and p['start_digest'] not in EMPTY_STARTS:
        print('The save of this session is damaged, so your main save was not changed. '
              'The damaged file is ' + str(produced))
        code = code or 1
    elif decision == 'interrupted' and before is None:
        print('The save was interrupted. No main save was created.')
    else:
        print('Your save was not changed (%s).' % decision)
        if code and stopped_in_trade(p['out']):
            return TRADE_EXIT
    if os.name == 'nt' and code == SETUP_EXIT:
        return 1  # A running game's exit must never suggest a fresh installation.
    return 1 if code in (REVIEW_EXIT, BLOCKED_EXIT, KEPT_EXIT, DAMAGED_EXIT, LOCKED_EXIT,
                          UNREAD_EXIT, TRADE_EXIT) else code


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
    """The save folder refused a write (read-only file, full disk, permissions), or the disk of the game folder is full:
    each session first copies the save there."""
    print('Could not write to the save folder %s (%s).\n'
          'Keep the game folder. After fixing the problem, start the game again to check for recoverable saves. '
          'First check that neither the disk of the save folder nor the disk of the game folder is full, and that '
          'you are allowed to change files in the save folder.' % (saves, error), file=sys.stderr)
    return BLOCKED_EXIT


def locked(error):
    """This account may not use the game folder. Nothing was started or changed."""
    print('Cannot start: this account is not allowed to use the game folder (%s: %s).\n'
          'Your saves were not changed. Extract the full package into a new folder that you can write to and run '
          'Setup there. Keep the old folder: it may hold progress from a session that did not close normally.'
          % (error.filename, error.strerror), file=sys.stderr)
    return LOCKED_EXIT


def is_in_folder(error, folder):
    """Whether the error names a file in this folder."""
    name = error.filename
    return isinstance(name, (str, os.PathLike)) and folder in (Path(name), *Path(name).parents)


def unread(error):
    """A file of an earlier session stays shut. Skipping it could lose progress without a word."""
    print('Cannot start: could not open a file of an earlier session (%s: %s).\n'
          'It may hold progress that is not in your main save yet. Keep the game folder and start the game again. '
          'If this message comes back, check that you are allowed to open that file.'
          % (error.filename, error.strerror), file=sys.stderr)
    return UNREAD_EXIT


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
        build = args.build.resolve()
        try:
            exe = find_exe(build)
            if not args.check:
                require_access(exe)
        except PermissionError as error:
            return locked(error)
        # Before anything else: keep the progress of a session that did not close normally.
        package = exe.parent.parent
        saves = (args.saves or data_home() / 'saves').resolve()
        if args.check:
            recovered = recover_everywhere(build, package, saves, saves / 'current.bin', apply=False)
        else:
            try:
                with save_transaction(saves):
                    recovered = recover_everywhere(build, package, saves, saves / 'current.bin')
                    add_missing_backup(saves / 'current.bin', saves, package)
            except OSError as error:
                return unread(error) if is_in_folder(error, package) else blocked(saves, error)
        if recovered:
            print(recovered)
        waiting = len(list((saves / 'review').glob('*.bin')))
        if waiting:
            print('Note: the review folder holds %d save(s) with other progress: %s' % (waiting, saves / 'review'))
        p = plan(args)
        p['env'].pop('IVALICE_DEV_START_NOTICE', None)
        notice = start_notice(recovered) if recovered else None
        lost = copies_of_lost_save(p)
        if lost:
            # Before a note about recovery: that one would say that the current save was not changed.
            notice = missing_notice(lost)
            print('%s\nThe save would be %s.' % (notice, p['current']))
            for folder in lost:
                copy = suggested_copy(p['saves'] / folder)
                if copy:
                    print('Suggested copy: %s' % copy)
            print('If you have a known good copy, read any note beside it. Close the game, copy the file into '
                  'the save folder and name the copy current.bin. Check the campaign before saving.')
        last_save = copy_with_last_save(p)
        if last_save:
            caution = origin_caution(p['package'], last_save)
            if not args.check:
                last_save = keep_last_save(p, last_save, caution)
            notice = last_save_notice(p, last_save)
            print('%s\nThe copy is %s%s\nTo go on with it, close the game, rename %s, copy that file next to it and '
                  'name the copy current.bin. Do it soon: old copies are deleted after some more sessions.'
                  % (notice, last_save, caution, p['current']))
        if notice and not args.check:
            p['env']['IVALICE_DEV_START_NOTICE'] = notice
    except IncompleteSetup as error:
        print('Cannot start: ' + str(error), file=sys.stderr)
        return SETUP_EXIT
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
    try:
        if ensure_controls(p['controls']):
            print('Wrote the default controls file (edit it to change buttons): ' + str(p['controls']))
    except OSError as error:
        print('Could not write the controls file (' + str(error) + '); using the built-in controls.')
    remove_old_runs(p['package'], needed=last_save and last_save.parent)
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
