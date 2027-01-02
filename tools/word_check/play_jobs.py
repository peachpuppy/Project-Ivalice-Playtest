"""Which words of the two DS screens stand nowhere in the 16:9 picture? Plays recorded routes without a display.

usage: play_jobs.py --game PACKAGE --watcher watcher.so --work FOLDER JOBS.json [NAME...]

PACKAGE is an installed Linux package (the folder with setup.sh). JOBS.json is a list of
  {"name": "shop", "route": "record.txt", "start": "save.bin", "language": "English"}   a recorded route, or
  {"name": "unit", "route": ..., "start": ..., "pokes": "pokes.txt", "until": 18368, "steps": "B40 Y110 .60 d15"}
Paths in it start at the folder of JOBS.json. "until" stops the recording at this picture; "steps" are keys to press
from there: a letter for the button (A B X Y L R, S = Start, u d l r = directions, . = none) and how many pictures the
step lasts. "pokes" are the recording's own memory writes; a file that changes a unit outside the clan is refused.
Results in FOLDER/out: NAME.txt.gz (the lists that window_watcher.cpp describes), NAME.json and one picture for each
group of missing words. list_findings.py puts them together. The caller sees to it that the computer is free:
--before COMMAND is run before each start and must succeed.
Build the watcher with: g++ -std=c++20 -O3 -shared -fPIC -Iruntime -Itools/word_check -o watcher.so
tools/word_check/window_watcher.cpp -ldl
"""
import argparse
import gzip
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

BUTTONS = {'A': 1, 'B': 2, 'S': 8, 'r': 16, 'l': 32, 'u': 64, 'd': 128, 'R': 256, 'L': 512, 'X': 1024, 'Y': 2048,
           '.': 0}
OWN_SETTINGS = ('IVALICE_', 'WORD_CHECK_', 'DISPLAY', 'WAYLAND')  # never taken over from the caller
PRESS_PICTURES = 5
TAIL_PICTURES = 30  # pictures after the last key
# The units of a battle that are not in the clan. Owner's rule: a test never changes the HP or stats of an enemy.
OTHER_UNITS = range(0x02129FB4, 0x0212B120)


def rows_with_steps(rows, until, steps):
    """The route's rows before picture `until`, then one press for each step."""
    kept = [row for row in rows if int(row.split()[0]) < until]
    if kept and int(kept[-1].split()[1]):
        kept.append(f'{until} 0')
    at = until + 1
    for step in steps.split():
        button, length = BUTTONS[step[0]], int(step[1:])
        if button:
            kept += [f'{at} {button}', f'{at + min(PRESS_PICTURES, length - 1)} 0']
        at += length
    kept.append(f'{at} 0')
    return kept


def switches(play_text, name):
    """The settings that the package itself uses for its Widescreen view."""
    body = re.search(r'(?ms)^' + name + r' = \{(.+?)^\}', play_text)[1]
    return dict(re.findall(r"'(IVALICE_DEV_[A-Z0-9_]+)': '([a-zA-Z0-9_-]+)'", body))


def symbol_address(program, symbol):
    for line in subprocess.run(['nm', str(program)], capture_output=True, text=True, check=True).stdout.splitlines():
        words = line.split()
        if len(words) == 3 and words[2] == symbol:
            return words[0]
    raise SystemExit(f'{program} does not name {symbol}')


def allowed_pokes(path):
    """The memory writes of a recording (PICTURE:ADDRESS:BYTES:VALUE). Stops at one that changes an enemy."""
    pokes = Path(path).read_text().replace(';', ' ').split()
    for poke in pokes:
        address, size = int(poke.split(':')[1], 0), int(poke.split(':')[2])
        if address < OTHER_UNITS.stop and address + size > OTHER_UNITS.start:
            raise SystemExit(f'{path}: {poke} changes a unit outside the clan. Such a recording is not played.')
    return ';'.join(pokes)


class Player:
    def __init__(self, arguments):
        package = arguments.game.resolve()
        self.tools = package / 'game/tools'
        self.program = next(package.glob('build/DevBoot/startup-*/native-build-*/ivalice_dev_boot'))
        self.assets = next(package.glob('build/DevBoot/startup-*/wide-assets.ivwa'))
        self.screen_at = symbol_address(self.program, 'dev_video_presented_screen')
        self.arguments = arguments
        self.routes = arguments.jobs.resolve().parent
        self.work = arguments.work.resolve()
        self.out = self.work / 'out'
        self.out.mkdir(parents=True, exist_ok=True)

    def environment(self, job, home, pictures):
        env = {name: value for name, value in os.environ.items() if not name.upper().startswith(OWN_SETTINGS)}
        play_text = (self.tools / 'play.py').read_text(encoding='utf-8')
        env.update(switches(play_text, 'SPEED'), **switches(play_text, 'WIDESCREEN'))
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
                   SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT='0x0001/0x0001',
                   LD_PRELOAD=str(self.arguments.watcher.resolve()), IVALICE_DEV_WINDOW_STATE='off',
                   IVALICE_DEV_RTC_SEED='20261124081147', IVALICE_DEV_SCREEN_HASH='1:9999999:1',
                   IVALICE_DEV_WIDE_ASSETS=str(self.assets), WORD_CHECK_SCREEN_AT=self.screen_at,
                   WORD_CHECK_OUT=str(pictures / 'words.txt'), WORD_CHECK_PICTURES=str(pictures),
                   **{name: str(home) for name in ('HOME', 'TMP', 'TEMP', 'LOCALAPPDATA', 'XDG_DATA_HOME')})
        if self.arguments.letters:
            env['WORD_CHECK_LETTERS'] = str(self.arguments.letters.resolve())
        if job.get('pokes'):
            env['IVALICE_DEV_RAM_POKE'] = allowed_pokes(self.routes / job['pokes'])
        env.update(job.get('settings', {}))
        return env

    def has_result(self, name):
        return (self.out / f'{name}.json').exists()

    def claim(self, name):
        """Two players can share one list: the one that makes the job's folder plays it."""
        folder = self.work / 'roots' / name
        try:
            folder.mkdir(parents=True)
        except FileExistsError:
            return False
        if self.has_result(name):  # the other one has finished it in the meantime
            folder.rmdir()
            return False
        return True

    def play(self, job):
        root = self.work / 'roots' / job['name'] / 'DevBoot'
        home, pictures = root / 'home', root / 'pictures'
        for folder in (home, pictures):
            folder.mkdir(parents=True)
        rows = [row for row in (self.routes / job['route']).read_text().splitlines() if row.strip()]
        if 'until' in job:
            rows = rows_with_steps(rows, job['until'], job.get('steps', ''))
        (root / 'route.txt').write_text('\n'.join(rows) + '\n')
        command = [sys.executable, '-B', str(self.tools / 'run_dev_boot.py'), '--exe', str(self.program),
                   '--out', str(root / 'run'), '--private-root', str(root), '--seconds', '9000', '--window',
                   '--input-replay', str(root / 'route.txt'), '--save-scratch', '--native-index', 'direct',
                   '--no-retention', '--replay-tail-frames', str(TAIL_PICTURES)]
        if job.get('start'):
            shutil.copyfile(self.routes / job['start'], root / 'start.bin')
            command += ['--save-source', str(root / 'start.bin')]
        began = time.time()
        with open(root / 'launch.log', 'w') as log:
            game = subprocess.Popen(command, env=self.environment(job, home, pictures), cwd=root, stdout=log,
                                    stderr=log, start_new_session=True)
            try:
                code = game.wait()
            except BaseException:  # stopped by hand: end our own game too
                os.killpg(game.pid, signal.SIGTERM)
                raise
        end = int(rows[-1].split()[0])
        result = self.keep(job, root, pictures, code, round(time.time() - began), end)
        shutil.rmtree(root.parent, ignore_errors=True)
        return result

    def keep(self, job, root, pictures, code, seconds, end):
        listed = pictures / 'words.txt'
        words = listed.read_text(encoding='utf-8', errors='replace') if listed.exists() else ''
        with gzip.open(self.out / f"{job['name']}.txt.gz", 'wt', encoding='utf-8') as packed:
            packed.write(words)
        for picture in sorted(pictures.glob('*.bmp')):
            subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-i', str(picture), '-pix_fmt', 'rgb24',
                            str(self.out / f"{job['name']}-{picture.stem}.png")],
                           stdin=subprocess.DEVNULL, check=False)
        log = root / 'run/stderr.log'
        text = log.read_text(errors='replace') if log.exists() else (root / 'launch.log').read_text(errors='replace')
        frames = re.findall(r'DEV_SCREEN_HASH frame=(\d+)', text)
        stop = [line for line in text.splitlines() if re.search('DEV_BOOT_STOP|DEV_BOOT_FAIL|rror', line)][-1:]
        missing = len(re.findall(r'(?m)^MISSING ', words))
        result = dict(name=job['name'], language=job.get('language', ''), starter=code, seconds=seconds,
                      last=int(frames[-1]) if frames else 0, end=end, missing=missing, stop=stop)
        (self.out / f"{job['name']}.json").write_text(json.dumps(result))
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--game', type=Path, required=True)
    parser.add_argument('--watcher', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--letters', type=Path, help='private text file with the letters of headings and numbers')
    parser.add_argument('--before', help='command that must succeed before each start')
    parser.add_argument('jobs', type=Path)
    parser.add_argument('names', nargs='*')
    arguments = parser.parse_args()
    for needed in (arguments.watcher, arguments.letters):
        # Without the watcher the game would play all the same, and nothing would seem to be missing.
        if needed and not needed.is_file():
            raise SystemExit(f'{needed} is not there')
    player = Player(arguments)
    for job in json.loads(arguments.jobs.read_text()):
        if arguments.names and job['name'] not in arguments.names:
            continue
        if player.has_result(job['name']):
            print(job['name'], 'has a result already: skipped', flush=True)
            continue
        if arguments.before and subprocess.run(arguments.before, shell=True).returncode:
            raise SystemExit('the computer is not free')
        if not player.claim(job['name']):
            print(job['name'], 'is taken by another player, or roots/ still has its folder from a run that broke off: '
                  'skipped', flush=True)
            continue
        print(time.strftime('%H:%M:%S'), json.dumps(player.play(job)), flush=True)


if __name__ == '__main__':
    main()
