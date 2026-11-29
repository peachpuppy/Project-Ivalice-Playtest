"""Exercise raw stdin identically on Windows and POSIX, with authored bytes."""
import csv
import io
import struct
import subprocess
import sys

executable = sys.argv[1]
# Include CR, LF and DOS EOF bytes: text-mode Windows stdin corrupts this input.
words = [0xE3A0000A, 0xE3A0000D, 0xE3A0001A]
run = subprocess.run([executable, 'arm', '0x02010000'],
    input=struct.pack('<3I', *words), stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
if run.returncode:
    raise SystemExit('Authored binary stdin decoding failed')
rows = list(csv.DictReader(io.StringIO(run.stdout.decode()), delimiter='\t'))
if [int(row['raw']) for row in rows] != words:
    raise SystemExit('Binary stdin bytes changed across the platform boundary')
for arguments, payload in [(['arm', ''], b'\0'*4), (['arm','1'], b'\0'*4),
                           (['arm','0x02010000'], b'\0'*3), (['thumb','0'], b'\0\xF0')]:
    bad = subprocess.run([executable, *arguments], input=payload, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, timeout=10)
    if bad.returncode != 2:
        raise SystemExit('Malformed authored input was not rejected')
print('Decoder binary stdin and malformed-input checks passed')
