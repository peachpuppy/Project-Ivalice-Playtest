"""Require a precise negative-control status; suppress code-derived diagnostics."""
import subprocess
import sys

expected = int(sys.argv[1])
arguments = sys.argv[2:]
marker = None
if arguments[:1] == ['--contains']:
    marker = arguments[1].encode('utf-8')
    arguments = arguments[2:]
run = subprocess.run(arguments, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
if run.returncode != expected:
    raise SystemExit('Expected process exit {}, received {}'.format(expected, run.returncode))
if marker is not None and marker not in run.stdout + run.stderr:
    raise SystemExit('Expected rejection diagnostic was absent')
print('Expected rejection confirmed (exit {})'.format(expected))
