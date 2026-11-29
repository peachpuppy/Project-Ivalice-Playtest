"""Stage the reviewed 3D-row hand-off adjustment to the pinned MIT runner 2D renderer.

The pinned ndsrecomp `runner/src/gpu2d.cpp` (MIT, copyright 2026 Matthew Stanley; see the
upstream LICENSE-MIT) copies each line's 3D row on the scheduler (game) thread when the line is
submitted, so that thread waits for the 3D renderer row by row. These byte edits let the line's
renderer (the 2D worker, or the scheduler when it helps at a drain) fetch the row itself. The
fetch is asked for through `nds_gpu3d_line_defer`, which this project's runtime answers with 0
(keep the original copy at submit) unless IVALICE_DEV_3D_ROWS selects the worker hand-off
(docs/DEV_LOG_GX_ROWS_20261126.md, docs/DECISIONS.md). Later reviewed edits: exact host-time
changes (speed-964) and the opt-in late frame-end drain (speed-965, IVALICE_DEV_2D_LATE,
docs/DEV_LOG_SPEED_965_20261127.md). The staged copy is written into the build
tree only; the upstream checkout and this repository never receive a copy of the file.
"""
import argparse
import hashlib
from pathlib import Path
from tempfile import NamedTemporaryFile


SOURCE = Path('runner/src/gpu2d.cpp')
STAGED = Path('dev-video-source/gpu2d.cpp')
REVISION = '54967a4e26bcd6ad46445d51bab3214decc3fd59'
SOURCE_LF_SHA256 = '408bf0b76391f606b0ae42e84f92f1e550a814a8f6f84e4178797ccfbb7b4b09'
COMPILED_SHA256 = 'f280f48cb6a449fe9e4382223530127a73fd3413fc73fc2b661e87b34d3d5df2'

INCLUDE = b'#include "emu_profile.h"\n'
VIDEO_EDITS = (
    # Project Ivalice runtime hooks (runtime/dev_video.cpp). defer: nonzero token = the row is
    # fetched later by whichever thread renders the line; 0 = copy it now (original path).
    (INCLUDE, INCLUDE + b'''
// Project Ivalice (prepare_dev_video_source.py): deferred 3D-row fetch hooks.
uint32_t nds_gpu3d_line_defer(int y);
void nds_gpu3d_line_fetch(int y, uint32_t token, uint32_t* out);
// Project Ivalice (prepare_dev_video_source.py, speed-965): late frame-end drain switch and its
// counters (runtime/dev_video.cpp, IVALICE_DEV_2D_LATE).
bool nds_gpu2d_dev_late_drain();
void nds_gpu2d_dev_late_stats(uint64_t* frames, uint64_t* fallbacks, uint64_t* rows);
'''),
    (b'''    std::array<uint32_t, 256> line3d_storage{};
    const uint32_t* line3d = nullptr;
''', b'''    std::array<uint32_t, 256> line3d_storage{};
    const uint32_t* line3d = nullptr;
    // Nonzero: line3d_storage is filled by the rendering thread (nds_gpu3d_line_fetch).
    uint32_t line3d_deferred = 0;
    // speed-965 late drain: this ring slot's fetch state (0 waiting, 1 being fetched, 2 done),
    // shared by the line's renderer and the line-192 fence; nullptr = the original path.
    std::atomic<uint32_t>* line3d_state = nullptr;
'''),
    (b'''    job.line3d = nullptr;
    job.direct_class''', b'''    job.line3d = nullptr;
    job.line3d_deferred = 0;
    job.line3d_state = nullptr;
    job.direct_class'''),
    (b'''        const uint32_t* const line3d = capture_uses_3d
            ? nds_gpu3d_capture_line(y) : nds_gpu3d_line(y);
        if (line3d) {''', b'''        job.line3d_deferred = nds_gpu3d_line_defer(y);
        const uint32_t* const line3d = job.line3d_deferred ? nullptr
            : capture_uses_3d ? nds_gpu3d_capture_line(y) : nds_gpu3d_line(y);
        if (job.line3d_deferred) job.line3d = job.line3d_storage.data();
        if (line3d) {'''),
    (b'''void render_line_job(LineJob& job, LineScratch& sc) {
''', b'''// Project Ivalice (speed-965): a pool job's deferred 3D row is fetched exactly once, by the
// line's renderer or by the late line-192 fence on the scheduler thread, whichever claims it
// first; the other waits until it is in the job's buffer. Same fetch, same row.
void ivalice_fetch_row(LineJob& job) {
    uint32_t expected = 0;
    if (job.line3d_state->compare_exchange_strong(expected, 1u, std::memory_order_acq_rel)) {
        nds_gpu3d_line_fetch(job.y, job.line3d_deferred, job.line3d_storage.data());
        job.line3d_state->store(2u, std::memory_order_release);
        return;
    }
    while (job.line3d_state->load(std::memory_order_acquire) != 2u)
        std::this_thread::yield();
}

void render_line_job(LineJob& job, LineScratch& sc) {
    if (job.line3d_deferred) {
        if (job.line3d_state) {
            ivalice_fetch_row(job);
        } else {
            nds_gpu3d_line_fetch(job.y, job.line3d_deferred, job.line3d_storage.data());
            job.line3d_deferred = 0;
        }
    }
'''),
    # speed-965 (docs/DEV_LOG_SPEED_965_20261127.md): late frame-end drain, opt-in through
    # nds_gpu2d_dev_late_drain(). Per-slot fetch states next to the ring's bookkeeping.
    (b'''uint64_t g_capture_apply_index = 0;
''', b'''uint64_t g_capture_apply_index = 0;
// Project Ivalice (speed-965): deferred-row fetch state per ring slot (late frame-end drain).
std::array<std::atomic<uint32_t>, kJobSlots> g_iv_row_state{};
'''),
    # submit: a late-drain job's row is claimed through its slot state.
    (b'''    latch_line(y, job);
''', b'''    latch_line(y, job);
    if (job.line3d_deferred && nds_gpu2d_dev_late_drain()) {
        std::atomic<uint32_t>& state = g_iv_row_state[head % kJobSlots];
        state.store(0u, std::memory_order_relaxed);   // published by the head store below
        job.line3d_state = &state;
    }
'''),
    # line 192: fetch the queued rows instead of draining (no staged capture write pending).
    (b'''void nds_gpu2d_finish_frame(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    g_front ^= 1;
}
void nds_gpu2d_vblank(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
''', b'''// Project Ivalice (prepare_dev_video_source.py, speed-965): late frame-end drain. At line 192
// the queued 2D jobs need only one thing that is about to change: their deferred 3D rows, which
// the next 3D frame (started right after this point) overwrites. Those rows are fetched here,
// each by whichever thread claims it first. The jobs keep rendering into the back buffer they
// latched (job.buffer), and the drain happens at the next fence instead: a guest VRAM, palette,
// OAM or VRAMCNT access, a present or capture of the frame (nds_gpu2d_framebuffer), a full
// ring, or line 0 of the next frame (nds_gpu2d_start_frame, unchanged). A staged display-capture
// write (guest-visible VRAM, also read by the next 3D frame's texture snapshot) keeps the
// drain here. Every job before g_capture_apply_index has completed (set by each drain).
namespace {
bool g_iv_frame_end_late = false;
uint64_t g_iv_late_frames = 0, g_iv_late_fallbacks = 0, g_iv_fence_rows = 0;
bool ivalice_late_frame_end() {
    Pool* const pool = g_pool.get();
    if (!pool || !nds_gpu2d_dev_late_drain()) return false;
    if (g_staged_bank_mask) {
        ++g_iv_late_fallbacks;
        return false;
    }
    const uint64_t head = pool->head.load(std::memory_order_relaxed);
    uint64_t first = g_capture_apply_index;
    if (head - first > kJobSlots) first = head - kJobSlots;
    for (uint64_t i = first; i < head; ++i) {
        LineJob& job = pool->jobs[i % kJobSlots];
        if (job.line3d_state) {
            ivalice_fetch_row(job);
            ++g_iv_fence_rows;
        }
    }
    ++g_iv_late_frames;
    return true;
}
} // namespace
void nds_gpu2d_dev_late_stats(uint64_t* frames, uint64_t* fallbacks, uint64_t* rows) {
    *frames = g_iv_late_frames;
    *fallbacks = g_iv_late_fallbacks;
    *rows = g_iv_fence_rows;
}
void nds_gpu2d_finish_frame(){
    if (g_iv_frame_end_late) g_iv_frame_end_late = false;
    else drain_pool(NDS_GPU2D_FENCE_FRAME);
    g_front ^= 1;
}
void nds_gpu2d_vblank(){
    g_iv_frame_end_late = ivalice_late_frame_end();
    if (!g_iv_frame_end_late) drain_pool(NDS_GPU2D_FENCE_FRAME);
'''),
    # speed-964 (docs/DEV_LOG_SPEED_964_20261127.md): exact host-time edits. Same pixels by
    # construction: force-inlined pure integer helpers, the per-pixel front/second choice made
    # with integer keys, and a per-line 64-entry channel table for the final colour conversion.
    (b'''uint32_t bg_view32(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
''', b'''// Project Ivalice (prepare_dev_video_source.py, speed-964): ask the compiler to inline the
// small pure per-pixel helpers (MSVC kept to_rgb32/brighten/compose as calls). No result changes.
#if defined(_MSC_VER)
#define IVALICE_HOT_INLINE __forceinline
#else
#define IVALICE_HOT_INLINE inline __attribute__((always_inline))
#endif
IVALICE_HOT_INLINE uint32_t bg_view32(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
'''),
    (b'''uint64_t bg_view64(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
''', b'''IVALICE_HOT_INLINE uint64_t bg_view64(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
'''),
    (b'uint32_t rgb6(uint16_t color) {\n', b'IVALICE_HOT_INLINE uint32_t rgb6(uint16_t color) {\n'),
    (b'uint32_t to_rgb32(uint32_t color) {\n', b'IVALICE_HOT_INLINE uint32_t to_rgb32(uint32_t color) {\n'),
    (b'uint32_t blend(uint32_t a, uint32_t b, uint32_t eva, uint32_t evb) {\n',
     b'IVALICE_HOT_INLINE uint32_t blend(uint32_t a, uint32_t b, uint32_t eva, uint32_t evb) {\n'),
    (b'uint32_t blend5(uint32_t a, uint32_t b, uint32_t alpha) {\n',
     b'IVALICE_HOT_INLINE uint32_t blend5(uint32_t a, uint32_t b, uint32_t alpha) {\n'),
    (b'uint32_t brighten(uint32_t c, uint32_t f, uint32_t bias = 8u) {\n',
     b'IVALICE_HOT_INLINE uint32_t brighten(uint32_t c, uint32_t f, uint32_t bias = 8u) {\n'),
    (b'uint32_t darken(uint32_t c, uint32_t f, uint32_t bias = 7u) {\n',
     b'IVALICE_HOT_INLINE uint32_t darken(uint32_t c, uint32_t f, uint32_t bias = 7u) {\n'),
    (b'''uint32_t compose(const Unit& u, const Pixel& top, const Pixel& below,
                 bool effects_enabled = true) {
''', b'''IVALICE_HOT_INLINE uint32_t compose(const Unit& u, const Pixel& top, const Pixel& below,
                 bool effects_enabled = true) {
'''),
    # compose_line6: the same two front candidates, chosen with integer keys.
    (b'''    const uint8_t prio3d = static_cast<uint8_t>(u.bgcnt[0] & 3u);
    auto ahead = [](const Pixel& a, const Pixel& b) {
        return a.priority < b.priority ||
               (a.priority == b.priority && a.order < b.order);
    };
    const NdsGpu2dWindowState window_state{u.dispcnt, u.win};
    for (int x = 0; x < 256; ++x) {
        const uint8_t window_mask = nds_gpu2d_window_mask(
            window_state, static_cast<uint8_t>(x), static_cast<uint8_t>(y),
            obj_window[x] != 0u);
        Pixel top = backdrop, below = backdrop;
        auto push = [&](const Pixel& p) {
            if (ahead(p, top)) { below = top; top = p; }
            else if (ahead(p, below)) { below = p; }
        };
        for (size_t i = 0; i < bg_count; ++i) {
            const uint16_t c = bg_lines[i].color[x];
            if (!(c & 0x8000u) || !(window_mask & (1u << active_bgs[i])))
                continue;
            const BgLine& l = bg_lines[i];
            push(Pixel{rgb6(static_cast<uint16_t>(c & 0x7FFFu)),
                       l.target, 0, l.prio, l.order, true});
        }
        if (bg0_3d && line3d && (window_mask & 0x01u)) {
            const uint32_t c3 = line3d[x];
            const uint8_t a3 = static_cast<uint8_t>((c3 >> 24) & 0x1Fu);
            // alpha 0 = fully transparent; the layer competes at BG0's
            // priority and order (melonDS DrawBG_3D).
            if (a3)
                push(Pixel{c3 & 0x003F3F3Fu, 0x01u, 0, prio3d, 1, true, a3});
        }
        if (obj[x].valid && (window_mask & 0x10u)) push(obj[x]);
        out[x] = compose(u, top, below, (window_mask & 0x20u) != 0u);
    }
}
''', b'''    const uint8_t prio3d = static_cast<uint8_t>(u.bgcnt[0] & 3u);
    // Project Ivalice (prepare_dev_video_source.py, speed-964): the same choice as the original
    // push() sequence (BGs in index order, then 3D, then OBJ; a candidate replaces top or
    // below only when strictly ahead), made with integer keys and without building a Pixel for
    // every candidate. "a ahead of b" is (a.priority, a.order) < (b.priority, b.order), i.e.
    // key(a) < key(b) with key = priority << 8 | order. That strict-insertion sequence keeps the
    // two smallest (key, arrival) candidates, so the BG layers may be offered in a stable key
    // order and only the first two visible ones can win; 3D and OBJ follow as before. Pixels
    // are built only for the two winners, exactly as the original built them.
    uint32_t bg_key[4] = {};
    size_t bg_rank[4] = {};
    for (size_t i = 0; i < bg_count; ++i) {
        bg_key[i] = (uint32_t{bg_lines[i].prio} << 8) | bg_lines[i].order;
        size_t j = i;
        while (j && bg_key[bg_rank[j - 1]] > bg_key[i]) {
            bg_rank[j] = bg_rank[j - 1];
            --j;
        }
        bg_rank[j] = i;
    }
    const uint32_t backdrop_key = (uint32_t{backdrop.priority} << 8) | backdrop.order;
    const uint32_t key3d = (uint32_t{prio3d} << 8) | 1u;
    constexpr unsigned kBackdrop = 4u, k3d = 5u, kObj = 6u;
    const NdsGpu2dWindowState window_state{u.dispcnt, u.win};
    for (int x = 0; x < 256; ++x) {
        const uint8_t window_mask = nds_gpu2d_window_mask(
            window_state, static_cast<uint8_t>(x), static_cast<uint8_t>(y),
            obj_window[x] != 0u);
        uint32_t top_key = backdrop_key, below_key = backdrop_key;
        unsigned top_src = kBackdrop, below_src = kBackdrop;
        unsigned offered = 0;
        for (size_t r = 0; r < bg_count && offered < 2u; ++r) {
            const size_t i = bg_rank[r];
            const uint16_t c = bg_lines[i].color[x];
            if (!(c & 0x8000u) || !(window_mask & (1u << active_bgs[i])))
                continue;
            ++offered;
            const uint32_t k = bg_key[i];
            if (k < top_key) {
                below_key = top_key;
                below_src = top_src;
                top_key = k;
                top_src = static_cast<unsigned>(i);
            } else if (k < below_key) {
                below_key = k;
                below_src = static_cast<unsigned>(i);
            }
        }
        uint32_t c3 = 0;
        uint8_t a3 = 0;
        if (bg0_3d && line3d && (window_mask & 0x01u)) {
            c3 = line3d[x];
            a3 = static_cast<uint8_t>((c3 >> 24) & 0x1Fu);
            // alpha 0 = fully transparent; the layer competes at BG0's
            // priority and order (melonDS DrawBG_3D).
            if (a3) {
                if (key3d < top_key) {
                    below_key = top_key;
                    below_src = top_src;
                    top_key = key3d;
                    top_src = k3d;
                } else if (key3d < below_key) {
                    below_key = key3d;
                    below_src = k3d;
                }
            }
        }
        if (obj[x].valid && (window_mask & 0x10u)) {
            const uint32_t k = (uint32_t{obj[x].priority} << 8) | obj[x].order;
            if (k < top_key) {
                below_key = top_key;
                below_src = top_src;
                top_key = k;
                top_src = kObj;
            } else if (k < below_key) {
                below_key = k;
                below_src = kObj;
            }
        }
        const auto pick = [&](unsigned src) -> Pixel {
            if (src < kBackdrop) {
                const BgLine& l = bg_lines[src];
                return Pixel{rgb6(static_cast<uint16_t>(l.color[x] & 0x7FFFu)),
                             l.target, 0, l.prio, l.order, true, 0};
            }
            if (src == k3d)
                return Pixel{c3 & 0x003F3F3Fu, 0x01u, 0, prio3d, 1, true, a3};
            if (src == kObj) return obj[x];
            return backdrop;
        };
        out[x] = compose(u, pick(top_src), pick(below_src), (window_mask & 0x20u) != 0u);
    }
}
'''),
    # render_engine_line, general path, display mode 1: one channel table per line.
    (b'''        } else if (mode == 1u) {
            for (int x = 0; x < 256; ++x)
                dst[x] = to_rgb32(bright(comp6[x]));
''', b'''        } else if (mode == 1u) {
            // Project Ivalice (prepare_dev_video_source.py, speed-964): brighten, darken and
            // to_rgb32 treat each 6-bit channel on its own (masked with 0x3F; a channel's result
            // depends only on that channel), so one 64-entry table per line gives exactly
            // to_rgb32(bright(c)) for every c.
            uint32_t level[64];
            for (uint32_t v = 0; v < 64u; ++v) {
                const uint32_t b = bright(v) & 0x3Fu;
                level[v] = (b << 2) | (b >> 4);
            }
            for (int x = 0; x < 256; ++x) {
                const uint32_t c = comp6[x];
                dst[x] = 0xFF000000u | (level[c & 0x3Fu] << 16) |
                         (level[(c >> 8) & 0x3Fu] << 8) | level[(c >> 16) & 0x3Fu];
            }
'''),
)

def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_pinned_source(upstream):
    original = (upstream / SOURCE).read_bytes()
    normalized = original.replace(b'\r\n', b'\n')
    if sha256(normalized) != SOURCE_LF_SHA256:
        raise ValueError('pinned runner 2D renderer source differs')
    return original, normalized


def staged_source(upstream, build):
    destination = build / STAGED
    if destination.resolve() == (upstream / SOURCE).resolve() or destination.is_symlink():
        raise ValueError('a separate 2D renderer build output is required')
    # These quoted includes must still resolve beside the original runner source.
    for name in ('gpu2d.h', 'host_profile.h', 'gpu2d_window.h', 'gpu3d.h', 'io.h', 'savestate.h',
                 'title_patches.h', 'vram.h', 'emu_profile.h'):
        if (destination.parent / name).exists():
            raise ValueError('generated 2D renderer directory shadows an upstream header: ' + name)
    return destination


def adjusted(upstream):
    _, source = read_pinned_source(upstream)
    for old, new in VIDEO_EDITS:
        if source.count(old) != 1:
            raise ValueError('expected one pinned 2D renderer edit location')
        source = source.replace(old, new)
    return source


def prepare(upstream, build):
    source = adjusted(upstream)
    if sha256(source) != COMPILED_SHA256:
        raise ValueError('adjusted 2D renderer source differs from its reviewed identity: ' + sha256(source))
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


def video_identity(upstream, build):
    original, _ = read_pinned_source(upstream)
    compiled = sha256(staged_source(upstream, build).read_bytes())
    if compiled != COMPILED_SHA256:
        raise ValueError('compiled 2D renderer source differs from its reviewed identity')
    return dict(reference_revision=REVISION, source=SOURCE.as_posix(), source_sha256=sha256(original),
                source_lf_sha256=SOURCE_LF_SHA256, compiled_source=STAGED.as_posix(), compiled_sha256=compiled)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('upstream', type=Path)
    parser.add_argument('build', type=Path)
    parser.add_argument('--check', action='store_true',
                        help='only verify the pinned source and the reviewed edits; write nothing')
    args = parser.parse_args()
    if args.check:
        compiled = sha256(adjusted(args.upstream))
        if compiled != COMPILED_SHA256:
            raise SystemExit('adjusted 2D renderer source differs from its reviewed identity: ' + compiled)
        print('ok', compiled)
    else:
        prepare(args.upstream, args.build)
