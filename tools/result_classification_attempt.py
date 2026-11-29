"""Scoped per-candidate at-most-once control; no process launcher or recovery.

Initialize ONLY through exclusive NEW candidate-directory creation, before build.
Run paths open an existing control, lock it, append and file-sync consumption.
No directory/volume flush or exactly-once-execution guarantee is claimed.
"""
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import stat

CONTROL_NAME = 'attempt-control-private.bin'
MAX_CONTROL = 8192


def prefix(binding):
    if type(binding) is not dict or set(binding)!={'schema','path','nonce','initial_prefix_sha256'} or \
            type(binding['schema']) is not int or binding['schema']!=1 or binding['path']!=CONTROL_NAME or \
            type(binding['nonce']) is not str or not re.fullmatch('[a-f0-9]{64}',binding['nonce']):
        raise ValueError('exact per-candidate control binding required')
    raw=('IVALICE_CLASSIFICATION_ATTEMPT_V1 '+binding['nonce']+'\n').encode('ascii')
    if binding['initial_prefix_sha256']!=hashlib.sha256(raw).hexdigest():
        raise ValueError('control prefix identity differs')
    return raw


def write_all(stream, raw):
    offset=0
    while offset<len(raw):
        count=stream.write(raw[offset:])
        if type(count) is not int or count<=0 or count>len(raw)-offset:
            raise OSError('control write made no valid progress')
        offset+=count


def initialize_new_candidate(directory):
    directory=Path(directory)
    directory.mkdir()  # Exclusive gate: existing candidates can NEVER initialize.
    nonce=os.urandom(32).hex()
    raw=('IVALICE_CLASSIFICATION_ATTEMPT_V1 '+nonce+'\n').encode('ascii')
    binding={'schema':1,'path':CONTROL_NAME,'nonce':nonce,
             'initial_prefix_sha256':hashlib.sha256(raw).hexdigest()}
    with (directory/CONTROL_NAME).open('xb',buffering=0) as stream:
        write_all(stream,raw);stream.flush();os.fsync(stream.fileno())
    return binding  # Any failure retains an unusable partial directory/control.


def consumption(binding, manifest_hash, executable_hash, admission_hash):
    prefix(binding)
    for value in (manifest_hash,executable_hash,admission_hash):
        if type(value) is not str or not re.fullmatch('[a-f0-9]{64}',value):
            raise ValueError('exact image/manifest/admission identities required')
    return {'schema':1,'state':'CONSUMED','initial_prefix_sha256':binding['initial_prefix_sha256'],
        'manifest_sha256':manifest_hash,'executable_sha256':executable_hash,'admission_sha256':admission_hash}


def record_bytes(record):
    return (json.dumps(record,sort_keys=True,separators=(',',':'))+'\n').encode('ascii')


def read_state(raw,binding):
    initial=prefix(binding)
    if type(raw) is not bytes or len(raw)>MAX_CONTROL or not raw.startswith(initial):
        raise ValueError('missing/partial/changed control; candidate unusable')
    tail=raw[len(initial):]
    if not tail:return 'UNUSED',None
    try:record=json.loads(tail.decode('ascii'))
    except (UnicodeError,ValueError):raise ValueError('ambiguous consumed control; never repair/retry')
    try:expected=consumption(binding,record['manifest_sha256'],record['executable_sha256'],record['admission_sha256'])
    except (KeyError,TypeError):raise ValueError('invalid consumed control')
    if record!=expected or tail!=record_bytes(expected):raise ValueError('invalid/partial consumed control')
    return 'CONSUMED',record


def inspect(directory,binding):
    prefix(binding)
    with existing_control(directory,writable=False) as stream:
        return read_state(stream.read(MAX_CONTROL+1),binding)


@contextmanager
def existing_control(directory,writable=True):
    path=Path(directory)/CONTROL_NAME
    info=path.lstat()  # Missing control is fatal, never create/truncate/replace.
    if not stat.S_ISREG(info.st_mode) or stat.S_ISLNK(info.st_mode) or \
            getattr(info,'st_file_attributes',0)&0x400 or path.resolve()!=path:
        raise ValueError('redirected/nonregular attempt control refused')
    with path.open('r+b' if writable else 'rb',buffering=0) as stream:
        os.set_inheritable(stream.fileno(),False)
        actual=os.fstat(stream.fileno())
        if not stat.S_ISREG(actual.st_mode) or (actual.st_dev,actual.st_ino)!=(info.st_dev,info.st_ino):
            raise ValueError('attempt control identity changed during open')
        yield stream


def lock(stream, release=False):
    stream.seek(0)  # CRT locking begins at the CURRENT offset, including past EOF.
    if os.name=='nt':
        import msvcrt
        msvcrt.locking(stream.fileno(),msvcrt.LK_UNLCK if release else msvcrt.LK_NBLCK,MAX_CONTROL)
    elif os.name=='posix':
        import fcntl
        fcntl.flock(stream.fileno(),fcntl.LOCK_UN if release else fcntl.LOCK_EX|fcntl.LOCK_NB)
    else:raise OSError('no supported nonblocking file-lock strategy')


@contextmanager
def consume_existing(directory,binding,record):
    if type(record) is not dict:raise ValueError('typed consumed record required')
    initial=prefix(binding);tail=record_bytes(record)
    expected=consumption(binding,record.get('manifest_sha256'),record.get('executable_sha256'),record.get('admission_sha256'))
    if len(initial)+len(tail)>MAX_CONTROL or tail!=record_bytes(expected):
        raise ValueError('bounded exact consumed record required')
    with existing_control(directory) as stream:
        locked=False
        try:
            lock(stream);locked=True
            stream.seek(0)
            if stream.read(MAX_CONTROL+1)!=initial:
                raise ValueError('control already consumed/partial/changed; no retry')
            stream.seek(len(initial))
            write_all(stream,tail)  # Append only; never truncate or restore UNUSED.
            stream.flush()
            os.fsync(stream.fileno())  # Windows: CRT _commit. Failure cannot yield.
            yield record  # Process creation may occur ONLY beyond this boundary.
        finally:
            if locked:lock(stream,release=True)
