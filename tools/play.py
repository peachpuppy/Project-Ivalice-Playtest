"""Play Project Ivalice from a build made by tools/build_from_rom.py.

usage: play.py --build DIR [--version widescreen|standard] [--saves DIR] [--controls FILE] [--check]

Your save lives in your own user folder (see --saves). Every session plays on a
scratch copy; after the window is closed normally and the game wrote a new save,
the old save is moved to backups/ (newest 20 kept) and the new one becomes current.
If a session ends without this step (the console window was closed, the PC lost
power, ...), the next start takes over that session's save, provided it started
from the save that is still current.

Buttons can be changed in controls.ini in the same user folder. It is written,
fully commented, on the first run; delete it to get the defaults back.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
RUNNER = HERE / 'run_dev_boot.py'
KEEP_BACKUPS = 20
KEEP_RUNS = 5
SAVE_BYTES = 65536
RECOVERED_NOTICE = ("Your last session didn't close normally. "
                    "The save it made was kept (the older one is in backups).")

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
            'F5: save state | F8: load state (also in the State menu; they never change your in-game save)\n'
            'Hold Tab: fast-forward | Hold Esc (1.5 s) or close the window: end the session\n'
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
# Save states (keyboard only; the game window's State menu also works):
#   SaveState = F5
#   LoadState = F8
# Remove the '#' and change the key to rebind; "none" turns the key off.
# Loading a state never changes your in-game save.
#
#   Kept for the game window (cannot be used here): Esc (hold to quit),
#   Tab (fast-forward), I (top screen), J (objective panel), F2, F11,
#   F10 and Alt.
#
# Gamepad buttons, by position (Xbox and PlayStation names both work):
#   South / Cross       East / Circle       West / Square    North / Triangle
#   L1 / LB             R1 / RB             L2 / LT          R2 / RT
#   Start / Options / Menu         Select / Back / Create / Share / View
#   DUp DDown DLeft DRight  (the D-pad; the left stick always moves it too)
#   Kept for the game window: L3 (objective panel) and R3 (top screen).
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


def data_home():
    if os.name == 'nt':
        return Path(os.environ.get('LOCALAPPDATA', Path.home() / 'AppData/Local')) / 'ProjectIvalice'
    return Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share')) / 'project-ivalice'


def ensure_controls(path):
    """Write the commented default controls file once; never overwrite the player's file."""
    if path.exists():
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(DEFAULT_CONTROLS_INI, encoding='utf-8')
    os.replace(tmp, path)
    return True


def find_exe(build):
    """The newest native build under BUILD/DevBoot/startup-*/native-build-*/."""
    names = ('ivalice_dev_boot.exe', 'ivalice_dev_boot')
    found = [d / n for d in sorted((build / 'DevBoot').glob('startup-*/native-build-*')) for n in names if (d / n).is_file()]
    if not found:
        raise ValueError('no built game under ' + str(build) + ' (run tools/build_from_rom.py first)')
    return found[-1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prune(folder, keep):
    items = sorted(folder.iterdir(), key=lambda p: p.name)
    for old in items[:-keep] if len(items) > keep else []:
        shutil.rmtree(old) if old.is_dir() else old.unlink()


def replace_current(saves, current, source):
    """Make SOURCE the current save: the old one goes to backups/ (newest KEEP_BACKUPS kept),
    and the new file is written beside current.bin first and then renamed over it, so
    current.bin is never a partly written file."""
    backups = saves / 'backups'
    backups.mkdir(parents=True, exist_ok=True)
    if current.is_file():
        shutil.copy2(current, backups / ('save-' + time.strftime('%Y%m%d-%H%M%S') + '.bin'))
        prune(backups, KEEP_BACKUPS)
    tmp = current.with_suffix('.tmp')
    shutil.copy2(source, tmp)
    os.replace(tmp, current)


# Session markers: build/DevBoot/startup-*/session-STAMP.json is written before the game
# starts and removed once finish() has handled the run-STAMP folder. A marker that is still
# there at the next start means that session ended without finish() (console window closed,
# process tree killed, power loss).
def marker_path(package, out):
    return package / ('session-' + out.name[len('run-'):] + '.json')


def write_marker(package, out, current):
    data = {'run': out.name, 'pid': os.getpid(), 'started': time.strftime('%Y-%m-%d %H:%M:%S'),
            'source_sha256': digest(current) if current.is_file() else None}
    path = marker_path(package, out)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data), encoding='utf-8')
    os.replace(tmp, path)
    return path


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


def recover(package, saves, current, apply=True):
    """Take over the save of the newest session that ended without finish(), when it started
    from the save that is still current and it holds a different, complete 64 KiB save.
    Returns a message for the player, or None."""
    now = digest(current) if current.is_file() else None
    for path in sorted(package.glob('session-*.json'), reverse=True):
        try:
            data = json.loads(path.read_text(encoding='utf-8'))
            run = package / str(data['run'])
        except (OSError, ValueError, KeyError, TypeError):
            continue
        if still_running(data.get('pid')):
            continue  # another window of the game is open right now
        produced = run / 'save-memory.bin'
        if data.get('source_sha256') != now or not produced.is_file():
            continue  # started from another save: never take it over
        save = produced.read_bytes()
        if len(save) != SAVE_BYTES or save == bytes([255]) * SAVE_BYTES or hashlib.sha256(save).hexdigest() == now:
            if apply:
                path.unlink()  # nothing new was saved in that session
            continue
        if not apply:
            return 'A session that did not close normally (%s) has newer progress; it will be kept.' % run.name
        replace_current(saves, current, produced)
        path.unlink()
        return ('Your last session (%s) did not close normally; the progress it saved was kept '
                '(the save before it is in backups/).' % run.name)
    return None


def plan(args):
    build = args.build.resolve()
    exe = find_exe(build)
    package = exe.parent.parent
    saves = (args.saves or data_home() / 'saves').resolve()
    current = saves / 'current.bin'
    stamp = time.strftime('%Y%m%d-%H%M%S')
    out = package / ('run-' + stamp)
    command = [sys.executable, '-B', str(RUNNER), '--exe', str(exe), '--out', str(out),
               '--player-session', '--window', '--window-audio', '--save-scratch',
               '--native-index', 'direct', '--private-root', str(package.parent), '--no-retention']
    if current.is_file():
        if current.stat().st_size != SAVE_BYTES:
            raise ValueError('current save is not a 64 KiB game save: ' + str(current))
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
    print('Save: ' + (str(p['current']) if p['current'].is_file() else 'none yet - a new game starts'))
    print('Controls: ' + str(p['controls']) + ('' if p['controls'].is_file() else ' (written on the first run)'))
    print('\n' + CONTROLS + '\n')


def finish(p, code):
    produced = p['out'] / 'save-memory.bin'
    if code != 0:
        print('The game stopped with code %s. Your save was not changed.' % code)
        print('Please report this with the files in: ' + str(p['out']))
        return code
    if not produced.is_file() or produced.stat().st_size != SAVE_BYTES:
        print('No save was produced; your save was not changed.')
        return 0
    if p['current'].is_file() and digest(p['current']) == digest(produced):
        print('Session finished; the save did not change.')
        return 0
    replace_current(p['saves'], p['current'], produced)
    print('Saved progress kept for next time (previous save is in backups/).')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', type=Path, required=True, help='folder written by tools/build_from_rom.py')
    ap.add_argument('--version', choices=('widescreen', 'standard'), default='widescreen')
    ap.add_argument('--saves', type=Path, help='save folder (default: your user data folder)')
    ap.add_argument('--title-art', type=Path, help='optional widescreen title artwork file (none is included)')
    ap.add_argument('--controls', type=Path, help='controls file (default: controls.ini in your user data folder)')
    ap.add_argument('--check', action='store_true', help='show what would run, without starting the game')
    args = ap.parse_args(argv)
    try:
        # Before anything else: keep the progress of a session that did not close normally.
        package = find_exe(args.build.resolve()).parent.parent
        saves = (args.saves or data_home() / 'saves').resolve()
        recovered = recover(package, saves, saves / 'current.bin', apply=not args.check)
        if recovered:
            print(recovered)
        p = plan(args)
        p['env'].pop('IVALICE_DEV_START_NOTICE', None)
        if recovered and not args.check:
            # Also shown for a few seconds in the game window, like "State saved".
            p['env']['IVALICE_DEV_START_NOTICE'] = RECOVERED_NOTICE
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
    old_runs = sorted(p['package'].glob('run-*'))
    for old in old_runs[:-KEEP_RUNS] if len(old_runs) > KEEP_RUNS else []:
        shutil.rmtree(old)
    for old in p['package'].glob('session-*.json'):  # markers of run folders removed above
        if not (p['package'] / ('run-' + old.stem[len('session-'):])).is_dir():
            old.unlink()
    staged = p['package'] / ('save-in-' + p['out'].name[len('run-'):] + '.bin')
    if p['current'].is_file():
        shutil.copy2(p['current'], staged)
    marker = write_marker(p['package'], p['out'], p['current'])
    try:
        code = subprocess.run(p['command'], env=p['env'], check=False).returncode
    finally:
        if staged.is_file():
            staged.unlink()
    result = finish(p, code)
    marker.unlink()  # only after finish() handled the save; otherwise the next start does
    return result


if __name__ == '__main__':
    sys.exit(main())
