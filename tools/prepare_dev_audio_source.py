# SPDX-License-Identifier: GPL-3.0-or-later AND MIT
# Project Ivalice: stage reviewed edits to the pinned ndsrecomp sound mixer (runner/src/spu.cpp) in the build tree only.
# The byte strings below quote short unchanged lines of spu.cpp so each edit lands in the right place.
# Those quoted lines come from ndsrecomp at 54967a4e26bcd6ad46445d51bab3214decc3fd59, Copyright (c) 2026
# Matthew Stanley, MIT License (upstream LICENSE-MIT; full text in docs/THIRD_PARTY_NOTICES.md).
# The edits and this script: Copyright (C) 2026 Project Ivalice contributors, GPL-3.0-or-later (see LICENSE).
# The pinned checkout is not changed and spu.cpp is not copied into this repository.
"""Stage the reviewed adjustments to the pinned MIT runner mixer in the build tree."""
import argparse
import hashlib
from pathlib import Path
from tempfile import NamedTemporaryFile


SOURCE = Path('runner/src/spu.cpp')
STAGED = Path('dev-audio-source/spu.cpp')
REVISION = '54967a4e26bcd6ad46445d51bab3214decc3fd59'
SOURCE_LF_SHA256 = 'cf99b91e5e6452221ee9fc64e7a4433f9fe2b00fd619968174d3b9398b1c6f4d'
COMPILED_SHA256 = 'f96f4a5b05f4a2746ac3ad520076cbc6d329734932217d6c4129ae2cfde1877f'

# Capture source selection and stereo pair mixing for the two hardware capture units.
RUN_CAPTURE = b'    void run(int32_t sample_value) {'
MIXER_EDITS = (
    (RUN_CAPTURE, b'''    int32_t capture_input(int32_t mixer, int32_t channel, int32_t partner) const {
        if (!(cnt & 2u)) return std::clamp(mixer >> 8, -0x8000, 0x7FFF);
        // The direct tap is post-volume, pre-pan, with 11 fractional bits.
        if (cnt & 1u) {
            // The hardware capture adder wraps its 16-bit result.
            const uint32_t bits = static_cast<uint32_t>((channel + partner) >> 11) & 0xFFFFu;
            return static_cast<int32_t>(bits ^ 0x8000u) - 0x8000;
        }
        // Even with addition off, two negative inputs saturate to -32768.
        if (channel < 0 && partner < 0) return -0x8000;
        return channel >> 11;
    }
''' + RUN_CAPTURE),
    (b'void mix() {', b'''void mix_channel_pair(unsigned unit, int32_t primary, int32_t partner,
                      int32_t& left, int32_t& right) {
    const Channel& a = g_channel[2 * unit];
    const Channel& b = g_channel[2 * unit + 1];
    const bool include_partner = !(g_cnt & (0x1000u << unit));
    if ((g_capture[unit].cnt & 0x81u) == 0x81u) {
        // Addition feeds the primary pan at full precision while its channel is enabled.
        if (include_partner && (a.cnt & 0x80000000u)) primary += partner;
    } else if (include_partner) {
        b.pan_output(partner, left, right);
    }
    a.pan_output(primary, left, right);
}

void mix() {'''),
    (b'''        g_channel[0].pan_output(ch0, left, right);
        g_channel[2].pan_output(ch2, left, right);
        if (!(g_cnt & 0x1000u)) g_channel[1].pan_output(ch1, left, right);
        if (!(g_cnt & 0x2000u)) g_channel[3].pan_output(ch3, left, right);
''', b'''        mix_channel_pair(0, ch0, ch1, left, right);
        mix_channel_pair(1, ch2, ch3, left, right);
'''),
    (b'g_capture[0].run(std::clamp(left >> 8, -0x8000, 0x7FFF));',
     b'g_capture[0].run(g_capture[0].capture_input(left, ch0, ch1));'),
    (b'g_capture[1].run(std::clamp(right >> 8, -0x8000, 0x7FFF));',
     b'g_capture[1].run(g_capture[1].capture_input(right, ch2, ch3));'),
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_pinned_source(upstream):
    original = (upstream / SOURCE).read_bytes()
    normalized = original.replace(b'\r\n', b'\n')
    if sha256(normalized) != SOURCE_LF_SHA256:
        raise ValueError('pinned runner mixer source differs')
    return original, normalized


def staged_source(upstream, build):
    destination = build / STAGED
    if destination.resolve() == (upstream / SOURCE).resolve() or destination.is_symlink():
        raise ValueError('a separate mixer build output is required')
    # These quoted includes must still resolve beside the original runner source.
    for name in ('spu.h', 'savestate.h', 'state.h', 'emu_profile.h'):
        if (destination.parent / name).exists():
            raise ValueError('generated mixer directory shadows an upstream header: ' + name)
    return destination


def prepare(upstream, build):
    _, source = read_pinned_source(upstream)
    for old, new in MIXER_EDITS:
        if source.count(old) != 1:
            raise ValueError('expected one pinned mixer edit location')
        source = source.replace(old, new)
    if sha256(source) != COMPILED_SHA256:
        raise ValueError('adjusted mixer source differs from its reviewed identity')
    destination = staged_source(upstream, build)
    if not destination.is_file() or destination.read_bytes() != source:
        destination.parent.mkdir(parents=True, exist_ok=True)
        # Replace an old generated file without following any hard link it may have.
        with NamedTemporaryFile(dir=destination.parent, delete=False) as temp:
            temporary = Path(temp.name)
            temp.write(source)
        try:
            temporary.replace(destination)
        finally:
            if temporary.exists():
                temporary.unlink()


def mixer_identity(upstream, build):
    original, _ = read_pinned_source(upstream)
    compiled = sha256(staged_source(upstream, build).read_bytes())
    if compiled != COMPILED_SHA256:
        raise ValueError('compiled mixer source differs from its reviewed identity')
    return dict(reference_revision=REVISION, source=SOURCE.as_posix(), source_sha256=sha256(original),
                source_lf_sha256=SOURCE_LF_SHA256, compiled_source=STAGED.as_posix(), compiled_sha256=compiled)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('upstream', type=Path)
    parser.add_argument('build', type=Path)
    args = parser.parse_args()
    prepare(args.upstream, args.build)
