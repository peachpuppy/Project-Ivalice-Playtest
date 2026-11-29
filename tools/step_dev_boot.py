"""Step a live headless development run or export its acknowledged cold replay."""
import argparse
from datetime import datetime, timezone
import json
import math
import os
from pathlib import Path
import re
import sys
import tempfile
import time

from retain_private_dev_boot import DEFAULT_ROOT, PACKAGE, checked, root_path

U64_MAX = (1 << 64) - 1
MAX_EVENTS = 8192
MAX_COMMANDS = 2048
BUTTONS = {key: 1 << bit for bit, key in enumerate(
    ('A', 'B', 'SELECT', 'START', 'RIGHT', 'LEFT', 'UP', 'DOWN', 'R', 'L', 'X', 'Y'))}


def private_run(path, root):
    root = root_path(root)
    run = checked(path, root)
    if (run.parent.parent != root or not PACKAGE.fullmatch(run.parent.name)
            or not re.fullmatch(r'run-[0-9]+', run.name)):
        raise ValueError('interactive output requires DevBoot/startup-YYYYMMDD-N/run-N')
    if not checked(run.parent / 'preparation.json', root).is_file():
        raise ValueError('interactive output requires a prepared package')
    return run


def button_mask(value):
    if re.fullmatch(r'[0-9]+', value):
        mask = int(value)
    else:
        keys = value.upper().split('+')
        if len(set(keys)) != len(keys) or any(key not in BUTTONS for key in keys):
            raise argparse.ArgumentTypeError('use DS buttons such as A, UP or L+A, or decimal mask')
        mask = sum(BUTTONS[key] for key in keys)
    if not 1 <= mask <= 4095:
        raise argparse.ArgumentTypeError('tap needs a nonzero 12-bit button mask')
    return mask


def events(data):
    if len(data) > MAX_EVENTS * 96:
        raise ValueError('replay exceeds supported size')
    rows = []
    lines = data.split(b'\n')
    if lines and not lines[-1]:
        lines.pop()
    for line in lines:
        # A final newline terminates the last row. Interior blank rows are invalid.
        if len(line.rstrip(b'\r')) > 94 or not re.fullmatch(rb'[ \t]*[0-9]+[ \t]+[0-9]+(?:[ \t]+[0-9]+[ \t]+[0-9]+)?[ \t\r]*', line):
            raise ValueError('expected decimal frame and button mask, optionally followed by stylus x and y')
        row = tuple(map(int, line.split()))
        frame, mask = row[:2]
        if frame > U64_MAX or mask > 4095 or (rows and frame <= rows[-1][0]):
            raise ValueError('invalid replay frame order or button mask')
        if len(row) == 4 and (row[2] >= 256 or row[3] >= 192):
            raise ValueError('stylus coordinates must be on the 256 by 192 lower screen')
        rows.append(row)
    if not rows or len(rows) > MAX_EVENTS or rows[-1][1] or len(rows[-1]) != 2:
        raise ValueError('a finite cold prefix ending in a release is required')
    return rows


def read_small(path, limit):
    with path.open('rb') as fp:
        data = fp.read(limit + 1)
    if len(data) > limit:
        raise ValueError('file exceeds its allowed size: ' + path.name)
    return data


def publish(path, data, *, same_ok=False):
    """Publish a complete immutable record. Two senders cannot replace one another."""
    checked(path)
    fd, temp = tempfile.mkstemp(dir=path.parent, prefix='.step-', suffix='.tmp')
    try:
        with os.fdopen(fd, 'wb') as fp:
            fp.write(data)
        try:
            if os.name == 'nt':
                os.rename(temp, path)  # Windows rename requires an absent destination.
            else:
                os.link(temp, path)
        except FileExistsError:
            if not same_ok or read_small(checked(path), len(data)) != data:
                raise ValueError('record already exists; inspect status before another command') from None
    finally:
        Path(temp).unlink(missing_ok=True)

def step_settings(args, env, root):
    names = ('DIR', 'AT', 'WAIT_SECONDS', 'MAX_COMMANDS')
    for name in names:
        env.pop('IVALICE_DEV_STEP_' + name, None)
    at = getattr(args, 'step_at', None)
    wait = getattr(args, 'step_wait_seconds', None)
    count = getattr(args, 'step_max_commands', None)
    if at is None:
        if wait is not None or count is not None:
            raise ValueError('step options require --step-at')
        return None
    run = private_run(args.out, root)
    if args.window or args.replay_tail_frames is not None:
        raise ValueError('interactive stepping requires headless mode without a replay-tail stop')
    wait = 600 if wait is None else wait
    count = 256 if count is None else count
    if not (1 <= at <= U64_MAX and 1 <= wait <= 1800 and 1 <= count <= MAX_COMMANDS):
        raise ValueError(f'invalid step frame, wait (1..1800 seconds) or command count (1..{MAX_COMMANDS})')
    for key, value in zip(names, (run / 'step', at, wait, count)):
        env['IVALICE_DEV_STEP_' + key] = str(value)
    return dict(at=at, wait_seconds=wait, max_commands=count)


def valid_integer(obj, key, low, high):
    value = obj[key]
    if type(value) is not int or not low <= value <= high:
        raise ValueError('invalid acknowledgement field: ' + key)
    return value


class Session:
    def __init__(self, run, root):
        self.run = private_run(run, root)
        self.step = checked(self.run / 'step', self.run)
        self.settings = json.loads(read_small(checked(self.run / 'step-settings.json', self.run), 512))
        valid_integer(self.settings, 'max_commands', 1, MAX_COMMANDS)
        path = checked(self.run / 'input-replay.txt', self.run)
        self.prefix = read_small(path, MAX_EVENTS * 96) if path.is_file() else b''
        self.rows = events(self.prefix) if self.prefix else []
        self.last = None
        self.supports_touch = False
        self.seq = -1
        self.slot = None

    def refresh(self, through_seq=None):
        limit = self.settings['max_commands'] if through_seq is None else through_seq
        if type(limit) is not int or not 0 <= limit <= self.settings['max_commands']:
            raise ValueError('requested step is outside this session')
        while self.seq < limit:
            seq = self.seq + 1
            path = checked(self.step / ('state-%04d.json' % seq), self.run)
            if not path.is_file():
                break
            state = json.loads(read_small(path, 4096))
            if valid_integer(state, 'seq', 0, MAX_COMMANDS) != seq or state['status'] not in ('paused', 'closed'):
                raise ValueError('unexpected acknowledgement order or status')
            frame = valid_integer(state, 'frame', 0, U64_MAX)
            mask = valid_integer(state, 'mask', 0, 4095)
            hold = valid_integer(state, 'hold', 0, 600)
            settle = valid_integer(state, 'settle', 0, 3600)
            start, release = state.get('press_frame'), state.get('release_frame')
            contact = ()
            if 'x' in state or 'y' in state:
                if not self.supports_touch or mask or 'x' not in state or 'y' not in state:
                    raise ValueError('invalid stylus acknowledgement')
                contact = (valid_integer(state, 'x', 0, 255), valid_integer(state, 'y', 0, 191))
            slot = state.get('capture_dir')
            if slot is not None and slot not in ('snapshots/slot-0', 'snapshots/slot-1'):
                raise ValueError('unexpected capture path')
            if seq == 0:
                supports_touch = state.get('supports_touch', False)
                if type(supports_touch) is not bool:
                    raise ValueError('invalid stylus capability')
                self.supports_touch = supports_touch
                expected = self.settings['at']
                if mask or contact or hold or settle or (self.rows and frame < self.rows[-1][0]):
                    raise ValueError('invalid initial pause')
            else:
                previous = self.last['frame']
                if self.last['status'] == 'closed':
                    raise ValueError('unexpected acknowledgement after close')
                if mask or contact:
                    if (hold == 0 or settle == 0 or type(start) is not int or type(release) is not int
                            or start != previous + 1 or release != start + hold):
                        raise ValueError('acknowledged tap has inconsistent frame times')
                    expected = release + settle
                else:
                    if hold or (not settle and state['status'] != 'closed'):
                        raise ValueError('invalid idle or close acknowledgement')
                    expected = previous + settle
            if frame != expected or (not (mask or contact) and (start is not None or release is not None)):
                raise ValueError('acknowledged frame differs from declared input timing')
            if mask or contact:
                if len(self.rows) + 3 > MAX_EVENTS:
                    raise ValueError(f'acknowledgement would exceed the {MAX_EVENTS}-event cold replay capacity')
                self.rows.extend(((start, mask, *contact), (release, 0)))
            self.slot = slot or self.slot
            self.last, self.seq = state, seq
            if state['status'] == 'closed':
                break

    def recording(self):
        if self.last is None:
            raise ValueError('no completed step is available')
        rows = self.rows.copy()
        frame = self.last['frame']
        if not rows or rows[-1][0] < frame:
            rows.append((frame, 0))
        if len(rows) > MAX_EVENTS:
            raise ValueError(f'cold replay exceeds {MAX_EVENTS} events')
        return rows

    def export(self):
        rows = self.recording()
        skip = len(events(self.prefix)) if self.prefix else 0
        suffix = b''.join((' '.join(map(str, row)) + '\n').encode('ascii') for row in rows[skip:])
        data = self.prefix + (b'\n' if self.prefix and not self.prefix.endswith(b'\n') and suffix else b'') + suffix
        path = checked(self.run / ('input-through-step-%04d.txt' % self.seq), self.run)
        publish(path, data, same_ok=True)
        return str(path)

    def summary(self):
        process = checked(self.run / 'process.json', self.run)
        result = dict(run=str(self.run), state=self.last, ended=process.is_file())
        active = not result['ended'] and not (self.last and self.last['status'] == 'closed')
        budget = dict(command_idle_limit_seconds=self.settings['wait_seconds'],
                      commands_remaining=max(0, self.settings['max_commands'] - max(0, self.seq)) if active else 0,
                      overall_timeout_seconds=None, overall_deadline_utc=None,
                      overall_remaining_seconds_estimate=None)
        deadline = self.settings.get('overall_deadline_unix_seconds')
        timeout = self.settings.get('overall_timeout_seconds')
        if (type(deadline) in (int, float) and math.isfinite(deadline) and 0 < deadline < 253402300799
                and type(timeout) in (int, float) and math.isfinite(timeout) and 0 < timeout <= 10800):
            budget.update(overall_timeout_seconds=timeout,
                          overall_deadline_utc=datetime.fromtimestamp(deadline, timezone.utc).isoformat(timespec='seconds'),
                          overall_remaining_seconds_estimate=max(0, min(timeout, int(deadline - time.time()))) if active else 0)
        result['time_budget'] = budget
        if self.last is not None:
            result['cold_events'] = len(self.recording())
            pending = self.step / 'commands' / ('command-%04d.txt' % (self.seq + 1))
            if self.last['status'] == 'paused' and checked(pending, self.run).is_file():
                result['pending_seq'] = self.seq + 1
            slot = self.slot
            if slot:
                result['screens'] = [str(checked(self.step / slot / (name + '.bmp'), self.run))
                                     for name in ('top', 'bottom')]
        return result

    def send(self, op, mask=0, hold=0, settle=0, contact=None):
        self.refresh()
        if self.last is None or self.last['status'] != 'paused':
            raise ValueError('a live acknowledged pause is required')
        if checked(self.run / 'process.json', self.run).exists():
            raise ValueError('the native run has already ended')
        seq = self.seq + 1
        if seq > self.settings['max_commands']:
            raise ValueError('interactive command limit reached')
        if op == 'close':
            text = '%d close\n' % seq
        else:
            if op == 'touch':
                if not self.supports_touch:
                    raise ValueError('this native step controller does not support live stylus commands')
                if (not contact or len(contact) != 2 or any(type(v) is not int for v in contact)
                        or not 0 <= contact[0] < 256 or not 0 <= contact[1] < 192 or mask):
                    raise ValueError('stylus coordinates must be on the 256 by 192 lower screen')
            tap = op == 'touch' or mask != 0
            if not (0 <= mask <= 4095 and 1 <= settle <= 3600 and (1 <= hold <= 600 if tap else hold == 0)):
                raise ValueError('tap hold must be 1..600 frames and settle/idle must be 1..3600 frames')
            delta = (1 + hold if tap else 0) + settle
            if self.last['frame'] + delta > U64_MAX:
                raise ValueError('action would overflow the completed-frame counter')
            if len(self.rows) + (2 if tap else 0) + 1 > MAX_EVENTS:
                raise ValueError(f'action would exceed the {MAX_EVENTS}-event cold replay capacity')
            if op == 'touch':
                text = '%d touch %d %d %d %d\n' % (seq, *contact, hold, settle)
            else:
                text = '%d %d %d %d\n' % (seq, mask, hold, settle)
        path = checked(self.step / 'commands' / ('command-%04d.txt' % seq), self.run)
        publish(path, text.encode('ascii'))
        return seq

    def await_ack(self, seq, timeout):
        deadline = time.monotonic() + timeout
        while True:
            self.refresh()
            if self.seq >= seq:
                return
            if checked(self.run / 'process.json', self.run).exists():
                raise ValueError('native process ended before acknowledgement; inspect process.json and stderr.log')
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise ValueError('still awaiting acknowledgement; inspect status before sending another command')
            time.sleep(min(remaining, 0.15))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    parser.add_argument('--private-root', type=Path, default=DEFAULT_ROOT,
                        help='existing DevBoot directory containing the prepared package')
    parser.add_argument('--wait', type=int, default=60, help='maximum seconds to wait for acknowledgement')
    actions = parser.add_subparsers(dest='action', required=True)
    for name in ('status', 'ready', 'close'):
        actions.add_parser(name)
    export = actions.add_parser('export')
    export.add_argument('--at-step', type=int, help='end the cold replay at an earlier acknowledged step')
    tap = actions.add_parser('tap')
    tap.add_argument('buttons', type=button_mask)
    touch = actions.add_parser('touch', help='tap one pixel on the lower DS screen')
    touch.add_argument('x', type=int)
    touch.add_argument('y', type=int)
    for action in (tap, touch):
        action.add_argument('--hold', type=int, default=4)
        action.add_argument('--settle', type=int, default=60)
    idle = actions.add_parser('idle')
    idle.add_argument('frames', type=int)
    args = parser.parse_args(argv)
    if not 0 <= args.wait <= 86400:
        parser.error('--wait must be 0..86400 seconds')
    deadline = time.monotonic() + args.wait
    if args.action == 'ready':
        run = private_run(args.run, args.private_root)
        config = checked(run / 'step-settings.json', run)
        while not config.is_file():
            if checked(run / 'process.json', run).exists() or time.monotonic() >= deadline:
                raise ValueError('runner has not initialized interactive stepping')
            time.sleep(min(0.15, max(0, deadline - time.monotonic())))
    session = Session(args.run, args.private_root)
    if args.action == 'export' and args.at_step is not None:
        session.refresh(through_seq=args.at_step)
        if session.seq != args.at_step:
            raise ValueError('the requested step has no acknowledgement')
        # The two image slots roll forward on every command. Only the input
        # history and its acknowledged frame are reliable at an earlier step.
        print(json.dumps(dict(run=str(session.run), step=session.seq, frame=session.last['frame'],
                              cold_replay=session.export()), indent=2))
        return
    session.refresh()
    if args.action == 'ready':
        session.await_ack(0, max(0, deadline - time.monotonic()))
    elif args.action == 'tap':
        session.await_ack(session.send('tap', args.buttons, args.hold, args.settle), args.wait)
    elif args.action == 'touch':
        seq = session.send('touch', hold=args.hold, settle=args.settle, contact=(args.x, args.y))
        session.await_ack(seq, args.wait)
        if session.seq == seq and session.last.get('reason') == 'invalid_command':
            raise ValueError('native step controller rejected the touch command')
    elif args.action == 'idle':
        session.await_ack(session.send('idle', settle=args.frames), args.wait)
    elif args.action == 'close':
        session.await_ack(session.send('close'), args.wait)
    result = session.summary()
    if args.action in ('export', 'close'):
        result['cold_replay'] = session.export()
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError) as error:
        sys.exit(str(error))
