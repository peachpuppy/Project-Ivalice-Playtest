"""Play Project Ivalice from a build made by tools/build_from_rom.py.

usage: play.py --build DIR [--version widescreen|standard] [--saves DIR] [--check]

Your save lives in your own user folder (see --saves). Every session plays on a
scratch copy; after the window is closed normally and the game wrote a new save,
the old save is moved to backups/ (newest 20 kept) and the new one becomes current.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
RUNNER = HERE / 'run_dev_boot.py'
SESSION_SECONDS = 10800  # the runner's own upper limit: sessions end after 3 hours
KEEP_BACKUPS = 20
KEEP_RUNS = 5
SAVE_BYTES = 65536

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
}

CONTROLS = ('Arrows: D-pad | Z or A: DS A (confirm) | X or B: DS B (back)\n'
            'S: DS X | Y: DS Y | Enter: Start | Shift: Select | Q / W: L / R\n'
            'A connected gamepad also works.\n'
            'Hold Tab: fast-forward | Esc or close the window: end the session\n'
            'Always save in the game before closing; only the game\'s own save is kept.')


def data_home():
    if os.name == 'nt':
        return Path(os.environ.get('LOCALAPPDATA', Path.home() / 'AppData/Local')) / 'ProjectIvalice'
    return Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share')) / 'project-ivalice'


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


def plan(args):
    build = args.build.resolve()
    exe = find_exe(build)
    package = exe.parent.parent
    saves = (args.saves or data_home() / 'saves').resolve()
    current = saves / 'current.bin'
    stamp = time.strftime('%Y%m%d-%H%M%S')
    out = package / ('run-' + stamp)
    command = [sys.executable, '-B', str(RUNNER), '--exe', str(exe), '--out', str(out),
               '--seconds', str(SESSION_SECONDS), '--window', '--window-audio', '--save-scratch',
               '--native-index', 'direct', '--private-root', str(package.parent), '--no-retention']
    if current.is_file():
        if current.stat().st_size != SAVE_BYTES:
            raise ValueError('current save is not a 64 KiB game save: ' + str(current))
        # The runner reads saves only from inside the build folder, so each session gets a copy there.
        command += ['--save-source', str(package / ('save-in-' + stamp + '.bin'))]
    env = dict(os.environ, **SPEED)
    if args.version == 'widescreen':
        env.update(WIDESCREEN)
        if args.title_art:
            if not args.title_art.is_file():
                raise ValueError('title art file not found: ' + str(args.title_art))
            env['IVALICE_DEV_TITLE_SKIN'] = str(args.title_art.resolve())
    return dict(command=command, env=env, saves=saves, package=package, current=current, out=out, exe=exe)


def describe(p, version):
    print('Project Ivalice playtest build (%s)' % version)
    print('Game: ' + str(p['exe']))
    print('Save: ' + (str(p['current']) if p['current'].is_file() else 'none yet - a new game starts'))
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
    backups = p['saves'] / 'backups'
    backups.mkdir(parents=True, exist_ok=True)
    if p['current'].is_file():
        shutil.copy2(p['current'], backups / ('save-' + time.strftime('%Y%m%d-%H%M%S') + '.bin'))
        prune(backups, KEEP_BACKUPS)
    tmp = p['current'].with_suffix('.tmp')
    shutil.copy2(produced, tmp)
    os.replace(tmp, p['current'])
    print('Saved progress kept for next time (previous save is in backups/).')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--build', type=Path, required=True, help='folder written by tools/build_from_rom.py')
    ap.add_argument('--version', choices=('widescreen', 'standard'), default='widescreen')
    ap.add_argument('--saves', type=Path, help='save folder (default: your user data folder)')
    ap.add_argument('--title-art', type=Path, help='optional widescreen title artwork file (none is included)')
    ap.add_argument('--check', action='store_true', help='show what would run, without starting the game')
    args = ap.parse_args(argv)
    try:
        p = plan(args)
    except (OSError, ValueError) as error:
        print('Cannot start: ' + str(error), file=sys.stderr)
        return 1
    describe(p, args.version)
    if args.check:
        print('Check only: nothing was started.')
        return 0
    p['saves'].mkdir(parents=True, exist_ok=True)
    old_runs = sorted(p['package'].glob('run-*'))
    for old in old_runs[:-KEEP_RUNS] if len(old_runs) > KEEP_RUNS else []:
        shutil.rmtree(old)
    staged = p['package'] / ('save-in-' + p['out'].name[len('run-'):] + '.bin')
    if p['current'].is_file():
        shutil.copy2(p['current'], staged)
    try:
        code = subprocess.run(p['command'], env=p['env'], check=False).returncode
    finally:
        if staged.is_file():
            staged.unlink()
    return finish(p, code)


if __name__ == '__main__':
    sys.exit(main())
