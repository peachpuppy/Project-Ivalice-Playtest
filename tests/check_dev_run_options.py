"""Exercise boot options using the tiny authored demo, without a game or a window.
CTest passes the demo executable, scratch directory and software 3D setting.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(mode='input-native', **settings):
    environment = {key: value for key, value in os.environ.items() if not key.startswith('IVALICE_DEV_')}
    environment.update({'IVALICE_DEV_' + key: value for key, value in settings.items()})
    return subprocess.run([executable, str(folder / 'unused'), mode], cwd=folder, env=environment,
                          capture_output=True, text=True, timeout=10)


def check_stop(result, reason):
    assert result.returncode == 86, (result.returncode, result.stdout, result.stderr)
    assert f'DEV_BOOT_STOP reason={reason} cpu=' in result.stderr, result.stderr


def check_success(result):
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)


def check_devices(software_3d):
    # Check which error comes first when several settings are invalid.
    invalid = dict(NATIVE_GXWAIT='off', NATIVE_SPI='0', NATIVE_RAMPOLL='0', NATIVE_WAIT_JUMP='2')
    for key, message in [('NATIVE_GXWAIT', 'census or 1'), ('NATIVE_SPI', '1 or exact'),
                         ('NATIVE_RAMPOLL', 'census or 1'), ('NATIVE_WAIT_JUMP', 'off, census or 1')]:
        check_stop(run(**invalid), f'IVALICE_DEV_{key} must be {message}')
        del invalid[key]

    for value in ('census', '1'):
        result = run(NATIVE_GXWAIT=value)
        if software_3d:
            check_success(result)
            assert f'DEV_NATIVE_DEVICES gxwait={value} spi=0 rampoll=0' in result.stderr, result.stderr
        else:
            check_stop(result, 'IVALICE_DEV_NATIVE_GXWAIT needs the software 3D device')

    for mode, serial, polling, label in [(1, '1', 'census', 'census'), (2, 'exact', '1', 'held')]:
        result = run(NATIVE_SPI=serial, NATIVE_RAMPOLL=polling, NATIVE_WAIT_JUMP=polling)
        check_success(result)
        assert f'DEV_NATIVE_DEVICES gxwait=off spi={mode} rampoll={mode}' in result.stderr, result.stderr
        assert f'DEV_NATIVE_WAIT_JUMP requested={polling} mode={label}' in result.stderr, result.stderr

    for value in ('', '0', 'off'):
        result = run(NATIVE_WAIT_JUMP=value)
        check_success(result)
        assert 'DEV_NATIVE_WAIT_JUMP requested=' not in result.stderr, result.stderr


def check_meter():
    # A bad tail also stops before opening a window if the meter check is skipped.
    result = run(PCM_METER_AT='0', WINDOW='1', REPLAY_TAIL_FRAMES='0')
    check_stop(result, 'PCM meter requires a headless run')
    for value in ('0', '-1', '+1', ' 1', '1x', str(1 << 64)):
        check_stop(run(PCM_METER_AT=value, INPUT_REPLAY='missing.txt'), 'invalid PCM meter frame')

    for options in ({}, {'PCM_METER_AT': ''}, {'PCM_METER_AT': str((1 << 64) - 1)}):
        result = run('halt-ime-off-arm9', **options)
        check_stop(result, 'halt idle limit')
        assert 'instructions=3\n' in result.stderr and 'DEV_PCM_METER' not in result.stderr, result.stderr

    result = run('halt-ime-off-arm9', PCM_METER_AT='009')
    check_stop(result, 'halt idle limit')
    reports = [line for line in result.stderr.splitlines() if line.startswith('DEV_PCM_METER')]
    assert len(reports) == 1 and reports[0].startswith('DEV_PCM_METER frame=9 produced='), reports


def check_replay():
    check_stop(run(INPUT_REPLAY='missing.txt', REPLAY_TAIL_FRAMES='0'), 'development input replay unavailable')
    recording = folder / 'input.txt'
    recording.write_text('0 1\n', encoding='ascii')
    check_stop(run(INPUT_REPLAY=recording.name, REPLAY_TAIL_FRAMES='0'), 'development input replay invalid')
    check_stop(run(REPLAY_TAIL_FRAMES='1'), 'invalid replay observation limit')
    recording.write_text('0 1\n1 0\n', encoding='ascii')
    for value in ('0', '3601', ' 1', '-1', '1x'):
        check_stop(run(INPUT_REPLAY=recording.name, REPLAY_TAIL_FRAMES=value), 'invalid replay observation limit')
    for value in ('1', '3600'):
        result = run('input-replay-first', INPUT_REPLAY=recording.name, REPLAY_TAIL_FRAMES=value)
        check_success(result)
        assert 'DEV_INPUT_REPLAY events=2' in result.stderr, result.stderr
        assert 'DEV_WINDOW_INPUT frame=0 buttons=001' in result.stderr, result.stderr


if __name__ == '__main__':
    executable = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix='boot-options-', dir=sys.argv[2]) as temporary:
        folder = Path(temporary).resolve()
        check_devices(sys.argv[3] == '1')
        check_meter()
        check_replay()
    print('Boot options, validation order, audio meter and replay limits passed')
