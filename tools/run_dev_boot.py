"""Bounded development process with fresh logs; no automatic retries."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time

import sys
import re
from dev_save_source import prepare_save_source, stage_save_source
from retain_private_dev_boot import DEFAULT_ROOT, PACKAGE, activity, retain, checked, root_path
from step_dev_boot import MAX_COMMANDS, MAX_EVENTS, events, publish, read_small, step_settings

def session_lock_options():
    """subprocess options that hand play.py's open session file on to the game program, so that the
    session counts as open for as long as the game runs, even if this helper is ended first."""
    value = os.environ.get('IVALICE_SESSION_LOCK', '')
    if not re.fullmatch(r'[0-9]{1,19}', value):
        return {}
    held = int(value)
    try:
        if os.name == 'nt':
            os.set_handle_inheritable(held, True)
            startup = subprocess.STARTUPINFO()
            startup.lpAttributeList = {'handle_list': [held]}
            return {'startupinfo': startup}
        os.fstat(held)
        return {'pass_fds': (held,)}
    except OSError:
        return {}  # not open here (for example, copied from another program's settings)

def capture_frame_list(text):
    parts = text.split(',')
    if not 1 <= len(parts) <= 8 or any(len(value)>20 or not re.fullmatch(r'[0-9]+', value) for value in parts):
        raise argparse.ArgumentTypeError('capture frames must be 1..8 positive unique frame numbers')
    frames = [int(value) for value in parts]
    if any(not 1 <= value <= 0xffffffffffffffff for value in frames) or len(set(frames)) != len(frames):
        raise argparse.ArgumentTypeError('capture frames must be 1..8 positive unique frame numbers')
    return sorted(frames)


def snapshot_frame_list(text):
    parts = text.split(',')
    if not 1 <= len(parts) <= 64 or any(len(value)>20 or not re.fullmatch(r'[0-9]+', value) for value in parts):
        raise argparse.ArgumentTypeError('snapshot frames must be 1..64 increasing positive frame numbers')
    frames = [int(value) for value in parts]
    if any(not 1 <= value <= 0xffffffffffffffff for value in frames) or frames != sorted(set(frames)):
        raise argparse.ArgumentTypeError('snapshot frames must be 1..64 increasing positive frame numbers')
    return frames


def snapshot_settings(a, env, root):
    """Developer save states (docs/DEV_SNAPSHOTS.md). Snapshots hold game memory, so they are
    written and read only inside the private DevBoot root."""
    for name in ('IVALICE_DEV_SNAPSHOT_AT', 'IVALICE_DEV_SNAPSHOT_OUT', 'IVALICE_DEV_SNAPSHOT_STOP', 'IVALICE_DEV_RESUME_FROM'):
        env.pop(name, None)
    info = {}
    snapshot_at, snapshot_out = getattr(a, 'snapshot_at', None), getattr(a, 'snapshot_out', None)
    snapshot_stop, resume_from = getattr(a, 'snapshot_stop', False), getattr(a, 'resume_from', None)
    if snapshot_at:
        if not snapshot_out:
            raise ValueError('--snapshot-at needs --snapshot-out')
        if len(snapshot_at) > 1 and '{frame}' not in str(snapshot_out):
            raise ValueError('--snapshot-out needs {frame} when several frames are given')
        private = checked(root)
        out = snapshot_out.absolute()
        checked(out.parent, private)
        if not out.parent.is_dir():
            raise ValueError('snapshot folder must exist')
        for frame in snapshot_at:
            target = Path(str(out).replace('{frame}', str(frame)))
            if target.exists():
                raise ValueError('snapshot output already exists: %s' % target)
        env['IVALICE_DEV_SNAPSHOT_AT'] = ','.join(str(frame) for frame in snapshot_at)
        env['IVALICE_DEV_SNAPSHOT_OUT'] = str(out)
        if snapshot_stop:
            env['IVALICE_DEV_SNAPSHOT_STOP'] = '1'
        info.update(snapshot_at=snapshot_at, snapshot_out=str(out), snapshot_stop=bool(snapshot_stop))
    elif snapshot_out or snapshot_stop:
        raise ValueError('--snapshot-out/--snapshot-stop need --snapshot-at')
    if resume_from:
        private = checked(root)
        source = checked(resume_from.absolute(), private)
        if not source.is_file():
            raise ValueError('--resume-from file not found')
        digest = hashlib.sha256()
        with source.open('rb') as handle:
            for block in iter(lambda: handle.read(1 << 20), b''):
                digest.update(block)
        env['IVALICE_DEV_RESUME_FROM'] = str(source)
        info.update(resume_from=str(source), resume_sha256=digest.hexdigest())
    return info


def selected_root(args):
    explicit = getattr(args, 'private_root', None)
    return root_path(explicit) if explicit is not None else DEFAULT_ROOT.absolute()


def replay_for_handoff(data, frame, trim):
    rows = events(data)
    if rows[-1][0] <= frame:
        if len(rows) == MAX_EVENTS and rows[-1][0] < frame:
            raise ValueError(f'cold replay has no room for its endpoint at frame {frame}')
        return data
    if not trim:
        raise ValueError('step frame must follow the prefix; use --trim-replay-to-step to branch earlier')
    kept = 0
    for row in rows:
        if row[0] > frame:
            break
        kept += 1
    if not kept:
        # The file format needs at least one row. The original input is neutral here.
        return f'{frame} 0\n'.encode('ascii')
    last = rows[kept - 1]
    if last[1] or len(last) == 4:
        release = next(row[0] for row in rows[kept:] if row[1:] == (0,))
        raise ValueError(f'input is held at frame {frame}; next neutral frame is {release}')
    # Preserve the original rows and line endings, including a release exactly at the handoff.
    return b'\n'.join(data.split(b'\n', kept)[:kept]) + b'\n'


def execute(a):
    root = selected_root(a)
    env=os.environ.copy()
    env.pop('IVALICE_DEV_NATIVE_INDEX',None)
    native_index=getattr(a,'native_index','off')
    if native_index not in ('off','direct'):raise ValueError('native index must be off or direct')
    env['IVALICE_DEV_NATIVE_INDEX']=native_index
    if getattr(a,'window_audio',False) and not a.window:raise ValueError('--window-audio requires --window')
    env.pop('IVALICE_DEV_PCM_METER_AT',None)
    meter=getattr(a,'pcm_meter_at',None)
    if meter is not None:
        if a.window or type(meter) is not int or not 1<=meter<=0xffffffffffffffff:
            raise ValueError('--pcm-meter-at requires a headless run and a positive 64-bit frame number')
        env['IVALICE_DEV_PCM_METER_AT']=str(meter)
    step = step_settings(a, env, root)
    trim_replay = getattr(a, 'trim_replay_to_step', False)
    if trim_replay and (not step or not a.input_replay):
        raise ValueError('--trim-replay-to-step requires --input-replay and --step-at')
    env.pop('IVALICE_DEV_PERFORMANCE',None)
    if a.performance:env['IVALICE_DEV_PERFORMANCE']='1'
    env.pop('IVALICE_DEV_CPU_SAMPLE',None)
    if a.cpu_sample:env['IVALICE_DEV_CPU_SAMPLE']='1'
    cpu_device_sample=getattr(a,'cpu_device_sample',False)
    env.pop('IVALICE_DEV_CPU_DEVICE_SAMPLE',None)
    if cpu_device_sample:
        if not a.cpu_sample or not a.performance:
            raise ValueError('--cpu-device-sample requires --cpu-sample and --performance')
        env['IVALICE_DEV_CPU_DEVICE_SAMPLE']='1'
    native_entry_sample=getattr(a,'native_entry_sample',False)
    env.pop('IVALICE_DEV_NATIVE_ENTRY_SAMPLE',None)
    if native_entry_sample:
        if not a.cpu_sample or not a.performance:
            raise ValueError('--native-entry-sample requires --cpu-sample and --performance')
        env['IVALICE_DEV_NATIVE_ENTRY_SAMPLE']='1'
    env.pop('IVALICE_DEV_INPUT_REPLAY',None)
    env.pop('IVALICE_DEV_REPLAY_TAIL_FRAMES',None)
    if a.replay_tail_frames is not None:
        if not a.input_replay or not 1<=a.replay_tail_frames<=3600:raise ValueError('replay observation needs explicit replay and1..3600 tail frames')
        env['IVALICE_DEV_REPLAY_TAIL_FRAMES']=str(a.replay_tail_frames)
    save_info,save_data=prepare_save_source(a,env,root)
    replay_info=None
    replay_data=None
    if a.input_replay:
        recording=a.input_replay.resolve(strict=True)
        replay_data = read_small(recording, MAX_EVENTS * 96)
        replay_info={'path':str(recording),'sha256':hashlib.sha256(replay_data).hexdigest()}
        if step:
            replay_data = replay_for_handoff(replay_data, step['at'], trim_replay)
            if trim_replay:
                replay_info['handoff_frame'] = step['at']
                replay_info['snapshot_sha256'] = hashlib.sha256(replay_data).hexdigest()
    env.pop('IVALICE_DEV_COPY_DIR',None)
    env.pop('IVALICE_DEV_FRAME_DIR',None)
    env.pop('IVALICE_DEV_CHECKPOINT_FRAME_DIR',None)
    env.pop('IVALICE_DEV_CAPTURE_FRAMES',None)
    env.pop('IVALICE_DEV_CAPTURE_FRAME_DIR',None)
    capture_frames=getattr(a,'capture_frames',[])
    if capture_frames:
        capture_root=checked(root)
        capture_out=checked(a.out,capture_root)
        if capture_root not in capture_out.parents:raise ValueError('frame samples require private development output')
        env['IVALICE_DEV_CAPTURE_FRAMES']=','.join(str(frame) for frame in capture_frames)
        env['IVALICE_DEV_CAPTURE_FRAME_DIR']=str((a.out/'sampled-frames').resolve())
    env.pop('IVALICE_DEV_SAVE_FILE',None)
    env.pop('IVALICE_DEV_WINDOW',None)
    if a.window:env['IVALICE_DEV_WINDOW']='1'
    # Player session: the game itself also drops its time, instruction and IPC limits.
    # Every other run (tests, replays, identity) keeps them, even if the caller's environment has it.
    env.pop('IVALICE_DEV_PLAYER_SESSION',None)
    if getattr(a,'player_session',False):
        if not a.window or a.input_replay or step:raise ValueError('--player-session requires an interactive window without replay or stepping')
        env['IVALICE_DEV_PLAYER_SESSION']='1'
    env.pop('IVALICE_DEV_WINDOW_AUDIO',None)
    if a.window and getattr(a,'window_audio',False):env['IVALICE_DEV_WINDOW_AUDIO']='1'
    if a.save_scratch:
        private=checked(root)
        if private not in checked(a.out,private).parents:raise ValueError('save scratch requires fresh private development output')
        env['IVALICE_DEV_SAVE_FILE']=str((a.out/'save-memory.bin').resolve())
    if a.frame_diagnostic:
        private=checked(root)
        if private not in checked(a.out,private).parents:raise ValueError('frame diagnostic requires private development output')
        env['IVALICE_DEV_FRAME_DIR']=str((a.out/'first-visible-frame').resolve())
        env['IVALICE_DEV_CHECKPOINT_FRAME_DIR']=str((a.out/'last-presented-frame').resolve())
    if a.copy_diagnostic:
        private=checked(root)
        if private not in checked(a.out,private).parents:raise ValueError('copy diagnostic requires private development output')
        env['IVALICE_DEV_COPY_DIR']=str(a.out.resolve())
    snapshot_info=snapshot_settings(a,env,root)
    a.out.mkdir()
    stage_save_source(a.out,env,save_data)
    if replay_data is not None:
        snapshot=a.out/'input-replay.txt'
        with snapshot.open('xb') as replay_file:replay_file.write(replay_data)
        env['IVALICE_DEV_INPUT_REPLAY']=str(snapshot.resolve())
    if step:
        # Informational wall-clock estimate; subprocess keeps enforcing its existing timeout.
        settings = dict(step, overall_timeout_seconds=a.seconds,
                        overall_deadline_unix_seconds=time.time() + a.seconds)
        publish(a.out / 'step-settings.json', json.dumps(settings).encode('ascii'))
    start=time.monotonic();status='RETURNED';code=None
    with (a.out/'stdout.log').open('xb') as stdout,(a.out/'stderr.log').open('xb') as stderr:
        try:code=subprocess.run([str(a.exe.resolve())],stdout=stdout,stderr=stderr,timeout=a.seconds,env=env,**session_lock_options()).returncode
        except subprocess.TimeoutExpired:status='TIMEOUT_KILLED'
    row={'status':status,'exit':code,'elapsed_seconds':time.monotonic()-start,'timeout_seconds':a.seconds,'native_index':native_index}
    if getattr(a,'player_session',False):row['player_session']=True
    if meter is not None:row['pcm_meter_at']=meter
    if getattr(a,'window_audio',False):row['window_audio']=True
    if capture_frames:
        row['capture_frames_requested']=capture_frames
        captured={int(frame) for frame in re.findall(r'^DEV_SAMPLE_FRAME_CAPTURED frame=([0-9]+)$',(a.out/'stderr.log').read_text(errors='replace'),re.M)}
        row['frame_captures']=[]
        for frame in capture_frames:
            paths=['sampled-frames/frame-%d/%s.bmp'%(frame,screen) for screen in ('top','bottom')]
            if frame in captured and all((a.out/path).is_file() for path in paths):
                row['frame_captures'].append(dict(frame=frame,top=paths[0],bottom=paths[1]))
    if step:row['step'] = step
    if a.performance:row['performance']=True
    if a.cpu_sample:row['cpu_sample']=True
    if cpu_device_sample:row['cpu_device_sample']=True
    if native_entry_sample:row['native_entry_sample']=True
    if replay_info:row['input_replay']=replay_info
    if snapshot_info:
        row.update(snapshot_info)
        log=(a.out/'stderr.log').read_text(errors='replace')
        row['snapshots_saved']=[dict(frame=int(m[0]),instructions=int(m[1]),path=m[2]) for m in re.findall(r'^DEV_SNAPSHOT_SAVED frame=([0-9]+) instructions=([0-9]+) bytes=[0-9]+ seconds=[0-9.]+ path=(.*)$',log,re.M)]
        restored=re.search(r'^DEV_SNAPSHOT_RESTORED frame=([0-9]+) instructions=([0-9]+)',log,re.M)
        if restored:row['resumed_at']=dict(frame=int(restored.group(1)),instructions=int(restored.group(2)))
    if save_info:row['save_source']=save_info
    if a.replay_tail_frames is not None:row['replay_tail_frames']=a.replay_tail_frames
    if a.window:
        row['window']=True
        row['user_closed']='DEV_WINDOW_CLOSED ' in (a.out/'stderr.log').read_text(errors='replace')
    (a.out/'process.json').write_text(json.dumps(row,indent=2))
    print(json.dumps(row))
    return code


def session_exit(a, code):
    """What this helper reports to play.py: the game's own result, so that the launcher can tell the
    player about a crash. Test, replay and capture runs keep ending with 0, as their scripts expect;
    their result is in process.json, which always has the exact number."""
    if not a.player_session or code == 0:
        return 0
    return code if code is not None and 0 < code < 256 else 1  # a killed process has no small number


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--exe',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--copy-diagnostic',action='store_true');p.add_argument('--frame-diagnostic',action='store_true');p.add_argument('--save-scratch',action='store_true');p.add_argument('--window',action='store_true',help='optional local display and keyboard controls')
    p.add_argument('--private-root',type=Path,help='explicit existing DevBoot directory for saves, diagnostics, leases and retention')
    p.add_argument('--save-source',type=Path,help='exact64KiB private save copied read-only into fresh scratch; requires --save-scratch')
    p.add_argument('--input-replay',type=Path,help='decimal frame and button mask per row, with optional lower-screen stylus x and y')
    p.add_argument('--window-audio',action='store_true',help='play mixed guest sound on the focused local viewer')
    p.add_argument('--capture-frames',type=capture_frame_list,default=[],metavar='N,N,...',help='save both screens at up to8 exact completed frames in fresh private output')
    p.add_argument('--step-at', type=int, help='pause headless native execution at this completed frame')
    p.add_argument('--trim-replay-to-step', action='store_true',
                   help='keep recorded input through --step-at, which must leave all buttons and the stylus released')
    p.add_argument('--step-wait-seconds', type=int, help='command inactivity timeout, default 600')
    p.add_argument('--step-max-commands', type=int, help=f'finite commands per run (1..{MAX_COMMANDS}), default 256')
    p.add_argument('--pcm-meter-at',type=int,metavar='FRAME',help='report retained stereo sample counts and peaks once at this headless video frame')
    p.add_argument('--performance',action='store_true',help='optional one-second host rendering/pacing summaries')
    p.add_argument('--native-index',choices=('off','direct'),default='off',help='experimental immutable native-table index; off preserves baseline lookup')
    p.add_argument('--cpu-sample',action='store_true',help='sparse CPU/device work samples; requires --performance')
    p.add_argument('--cpu-device-sample',action='store_true',help='break down sampled device work; requires --cpu-sample')
    p.add_argument('--native-entry-sample',action='store_true',help='report the most frequently sampled native entries; requires --cpu-sample')
    p.add_argument('--no-retention',action='store_true',help='explicitly skip automatic old-package compaction for this run')
    p.add_argument('--retention-pin',action='append',default=[],help='additional package basename to retain completely')
    p.add_argument('--replay-tail-frames',type=int,help='stop after1..3600 completed frames following final replay event')
    p.add_argument('--snapshot-at',type=snapshot_frame_list,metavar='F,F,...',help='developer save state: write the whole machine when these frames complete (docs/DEV_SNAPSHOTS.md)')
    p.add_argument('--snapshot-out',type=Path,metavar='FILE',help='snapshot file inside the private DevBoot root; {frame} is replaced by the frame')
    p.add_argument('--snapshot-stop',action='store_true',help='end the run after the last snapshot is written')
    p.add_argument('--resume-from',type=Path,metavar='FILE',help='start from a snapshot instead of frame 0 (same build, same --input-replay file, --save-scratch as when it was written)')
    duration = p.add_mutually_exclusive_group()
    duration.add_argument('--seconds', type=float, default=10)
    duration.add_argument('--player-session', action='store_true', help='interactive play until the player quits')
    a=p.parse_args()
    if a.player_session:
        if not a.window or a.input_replay or a.step_at is not None:
            p.error('--player-session requires an interactive window without replay or stepping')
        a.seconds = None
    if a.seconds is not None and not 0 < a.seconds <= 10800:raise ValueError('timeout must be positive and at most 10800 seconds')
    if a.window_audio and not a.window:p.error('--window-audio requires --window')
    if a.cpu_sample and not a.performance:p.error('--cpu-sample requires --performance')
    if a.cpu_device_sample and not a.cpu_sample:p.error('--cpu-device-sample requires --cpu-sample')
    if a.native_entry_sample and not a.cpu_sample:p.error('--native-entry-sample requires --cpu-sample')
    root = selected_root(a)
    package = a.out.absolute().parent
    managed = package.parent == root and PACKAGE.fullmatch(package.name)
    if managed:
        with activity(root, 'run'):
            code = execute(a)
        if a.no_retention:
            (a.out / 'retention-opt-out.json').write_text(json.dumps({'skipped': True, 'reason': '--no-retention'}))
        else:
            try:
                pins = list(a.retention_pin)
                for executable_package in a.exe.absolute().parents:
                    if executable_package.parent == root and PACKAGE.fullmatch(executable_package.name):
                        pins.append(executable_package.name)
                        break
                report = retain(root, package, apply=True, manifest=a.out / 'retention.jsonl', pins=pins)
                print('Storage retention: removed %d obsolete compiler bytes; evidence preserved.' % report['bytes'])
            except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
                (a.out / 'retention-error.json').write_text(json.dumps({'error': str(error)}))
                print('Storage retention stopped safely; see retention-error.json: ' + str(error), file=sys.stderr)
    else:
        code = execute(a)  # Authored/non-private runs never trigger private cleanup.
    return session_exit(a, code)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        if '--player-session' not in sys.argv:
            raise
        sys.exit(130)  # Ctrl+C in the player's terminal: the launcher says so, no traceback
