"""Shared rules for the playtester recipe (docs/PLAYTESTING.md, docs/DECISIONS.md).

A recipe describes how to recreate one native package from the tester's own
cartridge dump. It holds only addresses, names, hashes, observation counts and
small generated text that contains no game bytes. Everything derived from the
game (CPU images, code banks, translated C) is regenerated on the tester's PC:

* ``rom``        bytes sliced from the verified ROM (offset, length)
* ``card_boot``  14 bytes computed from the ROM header (chip ID and two header words)
* ``render``     a C array rendering of another generated .bin
* ``translate``  output of the pinned ndsrecomp translator for one bank
* ``stitch``     output of tools/prepare_region_blocks.py over the regenerated banks
* ``text``       stored in the recipe archive (path tokens restored on use)

No part of this module runs game code.
"""
import hashlib
import io
import json
import os
from pathlib import Path, PureWindowsPath
import re
import struct
import tarfile

ROM_SHA256 = '3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372'
ROM_SIZE = 134217728
NDSRECOMP_COMMIT = '54967a4e26bcd6ad46445d51bab3214decc3fd59'
NDSRECOMP_URL = 'https://github.com/RetroPortingToolKit/ndsrecomp.git'
TRANSLATOR_FLAGS = ['--validate-live-bytes', '--inline-leaf-max-insns', '0']
TRANSLATOR_ENV = {'NDSRECOMP_NO_RELOC_SCAN': '1'}
TOKENS = ('@IVALICE_PRIVATE@', '@IVALICE_TOOLS@')

# Owner-only diagnostics and test evidence; never part of a tester package.
EXCLUDED = re.compile(r'^(rowcounts-s2a-.*|gx\d+-trace-.*\.bin|cmp-offline-summary\.json|player-save-.*\.json'
                      r'|(?:observed|literal|table)-overlay-.*|blocks_cpu\d.*\.c|block-bank\.json|.*\.log|.*\.txt\.bak)$')
# Generated game code: hex byte rows (validation data) or long decimal byte arrays.
CODE_BYTES = re.compile(rb'(?:0x[0-9A-Fa-f]{2}u,\s*){8}|\{\s*(?:\d{1,3}\s*,\s*){24}|^[ \t]*(?:0x[0-9A-Fa-f]{2}u,)+[ \t]*\r?$', re.M)
PRIVATE_PATH = re.compile(rb'(?i)[A-Z]:(?:\\\\|\\|/)Users(?:\\\\|\\|/)|/home/[a-z0-9_-]+/')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def path_forms(path):
    """Spellings of one absolute path inside generated text: posix, native, JSON-escaped native."""
    text = str(path)
    if re.match(r'^[A-Za-z]:[\\/]', text):
        native = str(PureWindowsPath(text))
        posix = PureWindowsPath(text).as_posix()
    else:
        native = posix = text
    forms = [native.replace('\\', '\\\\'), native, posix]
    seen = []
    for form in forms:
        if form not in seen:
            seen.append(form)
    return seen


def token_forms(token):
    base = token[:-1]
    return [base + '_JSON@', base + '_NATIVE@', base + '_POSIX@']


def scrub(data, values):
    """Replace each known absolute path (all spellings) with its token; values: {token: path}."""
    text = data
    for token, path in values.items():
        for form, name in zip(path_forms(path), token_forms(token)):
            text = text.replace(form.encode('utf-8'), name.encode('ascii'))
    return text


def template_matches(data, values, want):
    """True if `data`, with the known paths put back as tokens, has the recipe's template sha256 `want`.

    On Windows a path has three different spellings, so scrub() knows which token each spelling was.
    On Linux/SteamOS all three spellings are the same text (forward slashes, no backslashes to escape),
    so scrub() cannot tell whether the template had the _JSON@, _NATIVE@ or _POSIX@ token there.
    Then every choice of one token form per path is tried (at most 3**3 = 27 small texts); the check
    stays exact: some choice must give exactly the recipe's hash."""
    if sha256(scrub(data, values)) == want:
        return True
    ambiguous = [token for token, path in values.items() if len(path_forms(path)) == 1]
    if not ambiguous:
        return False
    import itertools
    for choice in itertools.product(range(3), repeat=len(ambiguous)):
        text = data
        picked = dict(zip(ambiguous, choice))
        for token, path in values.items():
            forms = path_forms(path)
            if token in picked:
                text = text.replace(forms[0].encode('utf-8'), token_forms(token)[picked[token]].encode('ascii'))
            else:
                for form, name in zip(forms, token_forms(token)):
                    text = text.replace(form.encode('utf-8'), name.encode('ascii'))
        if sha256(text) == want:
            return True
    return False


def unscrub(data, values):
    text = data
    for token, path in values.items():
        forms = path_forms(path)
        while len(forms) < 3:
            forms.append(forms[-1])
        for form, name in zip(forms, token_forms(token)):
            text = text.replace(name.encode('ascii'), form.encode('utf-8'))
    return text


def check_publishable(name, data):
    """Raise if recipe text holds game bytes or a private absolute path."""
    if CODE_BYTES.search(data):
        raise ValueError('recipe file holds embedded byte arrays: ' + name)
    if PRIVATE_PATH.search(data):
        raise ValueError('recipe file holds a private absolute path: ' + name)


def newline_style(data):
    if b'\r\n' in data:
        if data.replace(b'\r\n', b'').count(b'\n'):
            raise ValueError('mixed line endings')
        return 'crlf'
    return 'lf'


def apply_newlines(data, style):
    data = data.replace(b'\r\n', b'\n')
    return data.replace(b'\n', b'\r\n') if style == 'crlf' else data


def render_inc(name, data, style):
    """The three C array spellings the preparation tools write."""
    if style == 'rows32':
        rows = ''.join(','.join(str(b) for b in data[i:i + 32]) + ',\n' for i in range(0, len(data), 32))
        return ('static const unsigned char %s[]={\n' % name + rows + '};\n').encode('ascii')
    if style == 'spaced':
        return ('static const unsigned char %s[] = {' % name + ','.join(map(str, data)) + '};\n').encode('ascii')
    if style == 'compact':
        return ('static const unsigned char %s[]={' % name + ','.join(map(str, data)) + '};\n').encode('ascii')
    raise ValueError('unknown C array style ' + style)


def card_boot(header, rom_size):
    """Chip ID and header words exactly as tools/add_private_card_source.py computes them."""
    capacity = 0x20000 << header[0x14]
    if not 0 < rom_size <= capacity <= 0x100000000:
        raise ValueError('unsupported cartridge capacity or file size')
    chip_id = 0xc2 | ((max(1, capacity >> 20) - 1) << 8)
    return struct.pack('<IIHH', chip_id, chip_id, int.from_bytes(header[0x15e:0x160], 'little'),
                       int.from_bytes(header[0x6c:0x6e], 'little')) + b'\x01\x00'


def toml_entries(config):
    """(address, mode) keys of a bank configuration's authoritative entry points."""
    keys = set()
    config = config.replace('\r\n', '\n')
    for block in re.split(r'\[\[entry_point\]\]', config)[1:]:
        addr = re.search(r'^addr=(\d+)$', block, re.M)
        mode = re.search(r'^mode="(arm|thumb)"$', block, re.M)
        if not addr or not mode:
            raise ValueError('entry point grammar differs')
        keys.add((int(addr[1]), mode[1]))
    return keys


def make_line_patch(raw, want):
    """Context-free line edits turning raw into want: [[start, end, [added lines]], ...].

    Only added lines are stored (they come from project tools, e.g. address-only stubs);
    removed and unchanged lines are referenced by position, never copied."""
    if len(raw) > 1 << 20:
        edits = git_line_patch(raw, want)
        if edits is not None and apply_line_patch(raw, edits) == want:
            return edits
    import difflib
    a, b = raw.split(b'\n'), want.split(b'\n')
    edits = []
    for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if tag != 'equal':
            edits.append([i1, i2, [line.decode('utf-8') for line in b[j1:j2]]])
    return edits


def git_line_patch(raw, want):
    """Fast path for large files (export only): git's diff, zero context lines."""
    import subprocess
    import tempfile
    with tempfile.TemporaryDirectory() as folder:
        a, b = Path(folder) / 'a', Path(folder) / 'b'
        a.write_bytes(raw + b'\n')
        b.write_bytes(want + b'\n')
        result = subprocess.run(['git', 'diff', '--no-index', '--no-color', '--unified=0', '--diff-algorithm=histogram',
                                 str(a), str(b)], capture_output=True)
    if result.returncode not in (0, 1):
        return None
    edits = []
    for line in result.stdout.split(b'\n'):
        hunk = re.match(rb'^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@', line)
        if hunk:
            start, count = int(hunk[1]), int(hunk[2]) if hunk[2] is not None else 1
            first = start if count == 0 else start - 1
            edits.append([first, first + count, []])
        elif edits and line.startswith(b'+') and not line.startswith(b'+++'):
            edits[-1][2].append(line[1:].decode('utf-8'))
    return edits


def apply_line_patch(raw, edits):
    """Integers in an edit's line list copy that line of the original (regenerated) input."""
    original = raw.split(b'\n')
    lines = list(original)
    for start, end, added in reversed(edits):
        lines[start:end] = [original[item] if isinstance(item, int) else item.encode('utf-8') for item in added]
    return b'\n'.join(lines)


def reference_lines(raw, edits):
    """Replace each added line that already occurs in raw by its line number (no copied text)."""
    index = {}
    for number, line in enumerate(raw.split(b'\n')):
        index.setdefault(line, number)
    out = []
    for start, end, added in edits:
        items = []
        for line in added:
            encoded = line.encode('utf-8')
            items.append(index[encoded] if encoded in index else line)
        out.append([start, end, items])
    return out


def patch_text(edits):
    """The literal text a patch would publish (for check_publishable)."""
    return '\n'.join(item for _, _, items in edits for item in items if isinstance(item, str)).encode('utf-8')


def deterministic_tar(files):
    """files: {name: bytes} -> reproducible .tar.xz bytes (sorted, fixed metadata)."""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode='w:xz', format=tarfile.PAX_FORMAT) as tar:
        for name in sorted(files):
            info = tarfile.TarInfo(name)
            info.size = len(files[name])
            info.mtime = 0
            info.mode = 0o644
            info.uid = info.gid = 0
            info.uname = info.gname = ''
            tar.addfile(info, io.BytesIO(files[name]))
    return buffer.getvalue()


def read_tar(data):
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:xz') as tar:
        # Listing every member up front would rewind the XZ stream to read the first file.
        for member in tar:
            name = member.name
            if (not member.isfile() or not name or name.startswith('.') or name.endswith((' ', '.'))
                    or re.search(r'[<>:"/\\|?*\x00-\x1f]', name)):
                raise ValueError('unexpected recipe archive member: ' + name)
            if name in files:
                raise ValueError('duplicate recipe archive member: ' + name)
            files[name] = tar.extractfile(member).read()
    return files


def verify_rom(path):
    """Stream-hash the tester's ROM; returns its header (first 0x200 bytes)."""
    path = Path(path)
    size = path.stat().st_size
    if size != ROM_SIZE:
        raise ValueError('this ROM is %d bytes; the supported FFTA2 USA dump is %d bytes' % (size, ROM_SIZE))
    digest = hashlib.sha256()
    with path.open('rb') as f:
        header = f.read(0x200)
        f.seek(0)
        for chunk in iter(lambda: f.read(1 << 20), b''):
            digest.update(chunk)
    if digest.hexdigest() != ROM_SHA256:
        raise ValueError('ROM sha256 %s is not the supported FFTA2 USA dump (%s)' % (digest.hexdigest(), ROM_SHA256))
    return header


def load_manifest(recipe):
    manifest = json.loads((Path(recipe) / 'manifest.json').read_text(encoding='utf-8'))
    if manifest.get('format') != 'ivalice-tester-recipe-1':
        raise ValueError('unknown recipe format')
    return manifest
