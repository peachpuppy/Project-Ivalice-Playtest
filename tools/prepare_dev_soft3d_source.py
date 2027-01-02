# SPDX-License-Identifier: GPL-3.0-or-later
# Project Ivalice: stage reviewed edits to the pinned melonDS software 3D device (build tree only).
#
# The edit fragments below and in soft3d_renderer_edits.py change melonDS's sources and are therefore offered
# under the GNU General Public License version 3 or (at your option) any later version, like
# melonDS itself (melonDS: copyright 2016-2024 melonDS team; pinned ndsrecomp shims and
# modifications: copyright 2026 Matthew Stanley; Project Ivalice additions: 2026 Project Ivalice
# contributors). The staged file keeps melonDS's own copyright and licence header unchanged. See
# docs/THIRD_PARTY_NOTICES.md, docs/licenses/GPL-3.0-ndsrecomp.txt and docs/DECISIONS.md
# (2026-11-27, staged software 3D renderer). This program is distributed WITHOUT ANY WARRANTY.
"""Put our edits into copies of three melonDS files, so the 3D picture can be wide and drawn by several threads.

Who calls it: tools/build_game_portable.py (Windows Setup), cmake/DevBoot.cmake (Linux, developers), and
tools/build_private_dev_boot.py, which records the hashes of the files in its receipt.

usage: prepare_dev_soft3d_source.py NDSRECOMP BUILD [--check]

What goes in
    NDSRECOMP   the pinned ndsrecomp checkout with melonDS's sources (GPL-3.0-or-later). It is never changed.
What comes out
    BUILD/dev-soft3d-source/GPU3D_Soft.cpp   the renderer
    BUILD/dev-soft3d-source/GPU3D.cpp        the geometry engine
    BUILD/dev-soft3d-header/GPU3D_Soft.h     the renderer's header
    With --check nothing is written; the hashes of the three results are printed.

Every source must have the expected SHA-256 (with LF line ends), every edit must fit exactly once, and every result
must have its reviewed SHA-256. Otherwise the tool stops before it writes anything. This repository never receives
a copy of the files. prepare_dev_video_source.py and prepare_dev_audio_source.py work the same way.

The renderer draws each 3D frame on one worker thread. Its edits (tools/soft3d_renderer_edits.py) add switches that
are off by default, so without them it behaves exactly like the pinned one:

- IVALICE_DEV_3D_BANDS=2..4: render one frame's 192 rows in that many bands at the same time (the
  render thread does band 0; helper threads with their own buffers, polygon list and stencil do
  the others) and publish the finished rows in line order as before.
- IVALICE_DEV_3D_BANDS_CHECK=1: also render every banded frame with the original serial code from
  a copy of the same starting buffers and stop on any difference.
- IVALICE_DEV_3D_STATS=1: diagnostic counters printed at shutdown.
- the render thread calls `dev_time_sample_adopt_thread` so the time sampler can sample it
  (IVALICE_DEV_TIME_SAMPLE_THREAD=3d).

docs/DEV_LOG_SOFT3D_20261127.md explains why each edit gives the same pixels.

The geometry engine has one change that is always on for pictures wider than 256: vertices keep the game's own x, so
whatever lies in the middle 256 columns gets the same pixels as in the 256-wide picture (runtime/dev_wide_clip.hpp
explains the fault). A 256-wide picture takes the original code, and the visibility test the game can read (BoxTest)
is unchanged at every width.

The header is changed for one number: how wide a picture may be. A Scion's summon fills both DS screens, 384 rows,
and 16:9 at that height is 684 columns wide; the pinned header stops at 448 (runtime/dev_two_screen_scene.hpp).
"""
import argparse
import hashlib
from pathlib import Path
import sys
from tempfile import NamedTemporaryFile
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from soft3d_renderer_edits import SOFT3D_EDITS  # noqa: E402

REVISION = '54967a4e26bcd6ad46445d51bab3214decc3fd59'  # of ndsrecomp

SOURCE = Path('runner/vendor/melonds/GPU3D_Soft.cpp')
STAGED = Path('dev-soft3d-source/GPU3D_Soft.cpp')
SOURCE_LF_SHA256 = 'de55d8fa0e4f2cfe4c1570b28c9f76f7d8a983d3441f28b87174580c7f5f5e2a'
COMPILED_SHA256 = '6c8384e1337d0dbb8a63880575ee96a22522f6dbe534290b2ca361adcc24e568'


GEOMETRY_SOURCE = Path('runner/vendor/melonds/GPU3D.cpp')
GEOMETRY_STAGED = Path('dev-soft3d-source/GPU3D.cpp')
GEOMETRY_LF_SHA256 = '08d1cd2ff2e4cdea97e7aa5dc19b8e01e570e26fcb194a2c39724bd208393727'
GEOMETRY_COMPILED_SHA256 = '74304740440461d17eaf9f7007359b680702d760a49738535faf1d43a51d3cbc'

GEOMETRY_EDITS = (
    # 1. The arithmetic, and when it applies.
    (b'''#include "GPU3D.h"

namespace melonDS
{
''', b'''#include "GPU3D.h"
// Project Ivalice (tools/prepare_dev_soft3d_source.py; build tree only; GPL-3.0-or-later like the
// rest of this file; changed 2026-12-21): exact widescreen clipping and projection.
#include "dev_wide_clip.hpp"

namespace melonDS
{
// Project Ivalice: the renderer's MaxRenderWidth (GPU3D_Soft.h).
static constexpr u32 IvWidestPicture = 684;

// Project Ivalice: the whole-screen viewport of a picture wider than the DS's.
static bool IvWideView(const GPU3D& gpu)
{
    return !gpu.GetGuestWideProjection() && gpu.GetRenderWidth() > 256 &&
        gpu.Viewport[0] == 0 && gpu.Viewport[4] == 256;
}

'''),
    # 2. Drawn polygons only (attribs): BoxTest keeps its scaled x and the original planes.
    (b'''    // X clipping
    nverts = ClipAgainstPlane<0, attribs>(gpu, vertices, nverts, clipstart);
''', b'''    // X clipping
    if constexpr (attribs) // Project Ivalice: at the wide edges, with x as the game sent it
        if (IvWideView(gpu))
            return dev_wide_clip::clip(vertices, nverts, clipstart, gpu.GetRenderWidth());
    nverts = ClipAgainstPlane<0, attribs>(gpu, vertices, nverts, clipstart);
'''),
    # 3. The DS's own pixel plus the width of one side.
    (b'''    vtx->FinalPosition[0] = posX & 0x1FF;
''', b'''    const bool iv_wide = IvWideView(*this); // Project Ivalice
    vtx->FinalPosition[0] = iv_wide ? dev_wide_clip::pixel(vtx->Position[0], w, RenderWidth) : posX & 0x1FF;
'''),
    (b'''        vtx->HiresPosition[0] = posX & 0x1FFF;
''', b'''        vtx->HiresPosition[0] = iv_wide ? dev_wide_clip::sixteenth(vtx->Position[0], w, RenderWidth) : posX & 0x1FFF;
'''),
    # 4. x is no longer scaled to a whole number before clipping.
    (b'''    // Preserve the native horizontal pixel scale while expanding the clip
    // volume and full-width viewport. Scaling clip X by 256/output_width is
    // equivalent to a wider horizontal projection; the vertical projection,
    // depth, guest matrices, and hardware registers remain unchanged.
    // Skipped under GuestWideProjection: the guest's own frustum is already
    // band-wide there, and applying both widenings compounds the FOV.
    if (!GuestWideProjection &&
        RenderWidth > 256 && Viewport[0] == 0 && Viewport[4] == 256)
        vertextrans->Position[0] = static_cast<s32>(
            (static_cast<s64>(vertextrans->Position[0]) * 256) /
            RenderWidth);
''', b'''    // Project Ivalice: x is not scaled by 256/RenderWidth here any more. The rounded result put
    // pixels right of the centre one column left; ClipPolygon and ProjectVertex widen the view.
'''),
    # 5. Pictures as wide as the staged header allows, and scrolled lines with room for them.
    # The class keeps its own two buffers: GPU3D.h is read by files that are not staged.
    (b'''    if (width > 448) width = 448;
''', b'''    if (width > IvWidestPicture) width = IvWidestPicture; // Project Ivalice
'''),
    (b'''u32* GPU3D::GetLine(int line) noexcept
{
''', b'''u32* GPU3D::GetLine(int line) noexcept
{
    static u32 ScrolledLine[IvWidestPicture]; // Project Ivalice: used in place of the shorter member
'''),
    (b'''const u32* GPU3D::GetAttrLine(int line) noexcept
{
''', b'''const u32* GPU3D::GetAttrLine(int line) noexcept
{
    static u32 ScrolledAttrLine[IvWidestPicture]; // Project Ivalice: used in place of the shorter member
'''),
)


HEADER_SOURCE = Path('runner/vendor/melonds/GPU3D_Soft.h')
# Not beside the sources: builds of older commits refuse a header there, and people share build folders and go back.
HEADER_STAGED = Path('dev-soft3d-header/GPU3D_Soft.h')
HEADER_LF_SHA256 = 'f5f82bdcef32ff84fc0d1ccbf8321a7adb56e5601c8b00ce5d953fd5d1e4c8f6'
HEADER_COMPILED_SHA256 = '03a3ba24572d0d547f8634b752c229b186879047af2fca7516c3288806843216'

HEADER_EDITS = (
    (b'''    static constexpr int MaxRenderWidth = 448;
''', b'''    // Project Ivalice (tools/prepare_dev_soft3d_source.py; build tree only; GPL-3.0-or-later like the
    // rest of this file; changed 2026-12-23): 448 in the original. 684 is 16:9 for a scene over
    // both DS screens.
    static constexpr int MaxRenderWidth = 684;
'''),
)


class Source(NamedTuple):
    """One file to change."""
    what: str
    source: Path          # in the ndsrecomp folder
    staged: Path          # in the build folder
    lf_sha256: str        # of the original with LF line ends
    compiled_sha256: str  # of the result
    edits: tuple          # (original piece, new piece) pairs


def renderer():
    return Source('software 3D renderer', SOURCE, STAGED, SOURCE_LF_SHA256, COMPILED_SHA256, SOFT3D_EDITS)


def geometry():
    return Source('geometry engine', GEOMETRY_SOURCE, GEOMETRY_STAGED, GEOMETRY_LF_SHA256,
                  GEOMETRY_COMPILED_SHA256, GEOMETRY_EDITS)


def header():
    return Source('software 3D renderer header', HEADER_SOURCE, HEADER_STAGED, HEADER_LF_SHA256,
                  HEADER_COMPILED_SHA256, HEADER_EDITS)


def all_files():
    return renderer(), header(), geometry()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_pinned_source(upstream, file):
    original = (upstream / file.source).read_bytes()
    normalized = original.replace(b'\r\n', b'\n')
    if sha256(normalized) != file.lf_sha256:
        raise ValueError('pinned melonDS %s source differs' % file.what)
    return original, normalized


def staged_source(upstream, build, file):
    """-> where the changed copy belongs, after checking that writing it there is safe"""
    destination = build / file.staged
    if destination.resolve() == (upstream / file.source).resolve() or destination.is_symlink():
        raise ValueError('a separate %s build output is required' % file.what)
    # Every other quoted include of a staged file must still resolve to the pinned melonDS headers.
    for name in ('GPU3D.h', 'GPU.h', 'NDS.h', 'Platform.h', 'types.h', 'FIFO.h',
                 'Savestate.h', 'NonStupidBitfield.h', 'GPU3D_ProjectionCache.h', 'SPI.h', 'SPI_Firmware.h',
                 'dev_wide_clip.hpp', 'GPU3D_Soft.h'):
        if name == file.staged.name:
            continue
        if (destination.parent / name).exists():
            raise ValueError('generated software 3D renderer directory shadows a header: ' + name)
    return destination


def adjusted(upstream, file):
    """-> the source with every edit in it"""
    _, source = read_pinned_source(upstream, file)
    for old, new in file.edits:
        if source.count(old) != 1:
            raise ValueError('expected one pinned %s edit location' % file.what)
        source = source.replace(old, new)
    return source


def reviewed(upstream, file):
    """-> the same, after comparing it with the reviewed result"""
    source = adjusted(upstream, file)
    if sha256(source) != file.compiled_sha256:
        raise ValueError('adjusted %s source differs from its reviewed identity: %s' % (file.what, sha256(source)))
    return source


def replace_file(destination, content):
    """Replace an old generated file without following any hard link it may have."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=destination.parent, delete=False) as stream:
        temporary = Path(stream.name)
        stream.write(content)
    try:
        temporary.replace(destination)
    finally:
        if temporary.exists():
            temporary.unlink()


def prepare(upstream, build):
    # Check every file before writing one.
    ready = [(staged_source(upstream, build, file), reviewed(upstream, file)) for file in all_files()]
    for destination, source in ready:
        if not destination.is_file() or destination.read_bytes() != source:  # an unchanged file is not compiled again
            replace_file(destination, source)


def identity(upstream, build, file):
    """What was compiled, for the build's receipt."""
    original, _ = read_pinned_source(upstream, file)
    compiled = sha256(staged_source(upstream, build, file).read_bytes())
    if compiled != file.compiled_sha256:
        raise ValueError('compiled %s source differs from its reviewed identity' % file.what)
    return dict(reference_revision=REVISION, source=file.source.as_posix(), source_sha256=sha256(original),
                source_lf_sha256=file.lf_sha256, compiled_source=file.staged.as_posix(), compiled_sha256=compiled)


def soft3d_identity(upstream, build):
    return dict(identity(upstream, build, renderer()), header=identity(upstream, build, header()),
                geometry=identity(upstream, build, geometry()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('upstream', type=Path)
    parser.add_argument('build', type=Path)
    parser.add_argument('--check', action='store_true',
                        help='only verify the pinned sources and the reviewed edits; write nothing')
    args = parser.parse_args()
    if args.check:
        for file in all_files():
            print('ok', file.staged.name, sha256(reviewed(args.upstream, file)))
    else:
        prepare(args.upstream, args.build)


if __name__ == '__main__':
    main()
