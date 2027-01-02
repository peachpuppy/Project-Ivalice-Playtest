#include "dev_perf.h"
#include "dev_frame_profile.h"
#include <array>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>

/* Where the program's own time goes, one report a second on stderr. Everything is off unless a setting asks for it:
 *   IVALICE_DEV_PERFORMANCE          DEV_PERF, DEV_PERF_FRAMES: painting, drawing, sleeping, slow frames
 *   IVALICE_DEV_CPU_SAMPLE           DEV_CPU_SAMPLE: what a turn of the two DS processors is spent on
 *   IVALICE_DEV_CPU_DEVICE_SAMPLE    DEV_CPU_DEVICE_SAMPLE: the same for the parts of the device work
 *   IVALICE_DEV_NATIVE_ENTRY_SAMPLE  DEV_NATIVE_ENTRY_*: which translated functions run the most (at the end)
 *   IVALICE_DEV_NATIVE_ENTRY_WINDOW  the same in every report
 * Each one needs those above it, only the last two do not need the device parts. */

// ---- the second's report: painting and drawing ----
static bool enabled;
static uint64_t epoch;
static uint64_t last_report;
static uint64_t last_frame;
static uint64_t report_frame; // last_frame at the last report
static uint64_t last_paint;
static uint64_t last_painted_frame;
static uint64_t paints;
static uint64_t unique_paints;
static uint64_t max_gap;   // between two paints
static uint64_t overshoot; // slept longer than asked for
static std::array<uint64_t, DEV_PERF_COUNT> work{};

// The time between two finished DS frames: the longest one, and how many took longer than 1, 1.5 and 2 display periods.
static constexpr std::array<uint64_t, 3> frame_limits{16666667u, 25000000u, 33333333u};
static uint64_t frame_stamp;
static uint64_t frame_max;
static uint64_t frame_over[frame_limits.size()];

static uint64_t now_ns() {
#ifdef IVALICE_DEV_PERF_TEST_NOW
    return IVALICE_DEV_PERF_TEST_NOW();
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
#endif
}

unsigned dev_perf_cpu_enabled;
unsigned dev_perf_cpu_active;
unsigned dev_perf_cpu_device_enabled;
// IVALICE_DEV_FRAME_PROFILE (dev_frame_profile.h). ivalice_dev_boot.c sets it up.
extern "C" {
DevFrameProfileState dev_fprof;
}
unsigned dev_perf_native_enabled;

// ---- which translated functions run ----
struct NativeRowSample {
    uint32_t count;
    uint32_t pc_mode; // the address, with Thumb in bit 0: that bit is free in both modes
    uint32_t window;  // samples since the last report, only with IVALICE_DEV_NATIVE_ENTRY_WINDOW
};

struct NativeCpuSamples {
    std::unique_ptr<NativeRowSample[]> rows;
    unsigned count = 0;
    uint64_t samples = 0;
};

static std::array<NativeCpuSamples, 2> native_samples;
static uint64_t native_dropped;
static unsigned native_window_enabled;
static std::array<uint64_t, 2> native_window_samples{};
static constexpr unsigned native_window_limit = 16;
static constexpr unsigned native_top_limit = 32;
static constexpr size_t native_byte_limit = 16u * 1024u * 1024u;

// ---- what a processor's turn is spent on ----
struct CpuStamp {
    uint64_t ns;
    uint64_t render; // render_total_ns at this moment: drawing is not the processor's work
};

// The turn that is being measured.
struct CpuPending {
    CpuStamp turn;
    std::array<CpuStamp, DEV_CPU_PHASE_COUNT> starts{};
    std::array<uint64_t, DEV_CPU_PHASE_COUNT> ns{};
    unsigned open = 0; // a bit for each phase that has begun
    bool invalid = false;
    std::array<uint64_t, DEV_DEVICE_COUNT> device_sections{};
    CpuStamp device_start{};
    unsigned device_section = DEV_DEVICE_TIMER;
};

struct CpuStats {
    uint64_t turns = 0;
    uint64_t samples = 0;
    uint64_t turn_ns = 0;
    uint64_t render_ns = 0;
    uint64_t device_ns = 0;
    uint64_t select_ns = 0;
    uint64_t bytes_ns = 0;
    uint64_t native_ns = 0;
    uint64_t residual_ns = 0;
    std::array<uint64_t, DEV_DEVICE_COUNT> device_sections{};
};

static std::array<std::array<CpuStats, DEV_CPU_PATH_COUNT>, 2> cpu_stats{};
static CpuPending cpu_pending;
static uint64_t render_total_ns; // spent drawing since the start
static uint64_t cpu_dropped;     // measurements that did not add up
static uint32_t cpu_rng;
static unsigned cpu_until; // turns until the next one is measured
static unsigned cpu_current;

// A random number of turns, so that the samples do not fall in step with a loop of the game.
static unsigned cpu_interval() {
    cpu_rng ^= cpu_rng << 13;
    cpu_rng ^= cpu_rng >> 17;
    cpu_rng ^= cpu_rng << 5;
    return 512u + (cpu_rng & 1023u);
}

static CpuStamp cpu_stamp() {
    return CpuStamp{now_ns(), render_total_ns};
}

// The time between two moments without the drawing in it. False if the clock does not add up.
static bool cpu_duration(CpuStamp from, CpuStamp to, uint64_t& net) {
    if (to.ns < from.ns || to.render < from.render) {
        return false;
    }
    const uint64_t wall = to.ns - from.ns;
    const uint64_t render = to.render - from.render;
    if (render > wall) {
        return false;
    }
    net = wall - render;
    return true;
}

static bool setting_enabled(const char* name) {
#ifdef _MSC_VER
    size_t length = 0;
    char setting[2]{};
    return !getenv_s(&length, nullptr, 0, name) && length == 2 && !getenv_s(&length, setting, sizeof(setting), name) &&
           setting[0] == '1';
#else
    const char* setting = std::getenv(name);
    return setting && setting[0] == '1' && !setting[1];
#endif
}

static void clear_frame_times() {
    frame_max = frame_over[0] = frame_over[1] = frame_over[2] = 0;
}

static void clear_report() {
    paints = unique_paints = max_gap = overshoot = 0;
    work.fill(0);
}

static void reset_cpu_samples() {
    dev_perf_cpu_active = 0;
    cpu_pending = {};
    cpu_stats = {};
    cpu_dropped = render_total_ns = 0;
    cpu_current = 0;
    cpu_rng = 0x6d2b79f5u;
    cpu_until = cpu_interval();
}

void dev_perf_reset() {
    enabled = setting_enabled("IVALICE_DEV_PERFORMANCE");
    epoch = last_report = enabled ? now_ns() : 0;
    last_frame = report_frame = last_paint = 0;
    frame_stamp = epoch;
    clear_frame_times();
    last_painted_frame = UINT64_MAX;
    clear_report();
    reset_cpu_samples();
    dev_perf_cpu_enabled = enabled && setting_enabled("IVALICE_DEV_CPU_SAMPLE");
    dev_perf_cpu_device_enabled = dev_perf_cpu_enabled && setting_enabled("IVALICE_DEV_CPU_DEVICE_SAMPLE");
    dev_perf_native_enabled = dev_perf_cpu_enabled && setting_enabled("IVALICE_DEV_NATIVE_ENTRY_SAMPLE");
    native_samples = {};
    native_dropped = 0;
    native_window_enabled = dev_perf_native_enabled && setting_enabled("IVALICE_DEV_NATIVE_ENTRY_WINDOW");
    native_window_samples = {};
}

void dev_perf_native_prepare(unsigned cpu0_rows, unsigned cpu1_rows) {
    if (!dev_perf_native_enabled) {
        return;
    }
    native_samples[0].count = cpu0_rows;
    native_samples[1].count = cpu1_rows;
    const uint64_t rows = static_cast<uint64_t>(cpu0_rows) + cpu1_rows;
    if (!cpu0_rows || !cpu1_rows || rows > native_byte_limit / sizeof(NativeRowSample)) {
        return;
    }
    std::unique_ptr<NativeRowSample[]> cpu0(new (std::nothrow) NativeRowSample[cpu0_rows]());
    if (!cpu0) {
        return;
    }
    std::unique_ptr<NativeRowSample[]> cpu1(new (std::nothrow) NativeRowSample[cpu1_rows]());
    if (!cpu1) {
        return;
    }
    native_samples[0].rows = std::move(cpu0);
    native_samples[1].rows = std::move(cpu1);
}

void dev_perf_native_entry(unsigned cpu, unsigned row, uint32_t pc, unsigned thumb) {
    if (!dev_perf_native_enabled || !dev_perf_cpu_active) {
        return;
    }
    if (cpu >= native_samples.size() || cpu != cpu_current || thumb > 1 || (pc & (thumb ? 1u : 3u))) {
        ++native_dropped;
        return;
    }
    auto& bank = native_samples[cpu];
    if (!bank.rows || row >= bank.count) {
        ++native_dropped;
        return;
    }
    auto& sample = bank.rows[row];
    const uint32_t pc_mode = pc | thumb;
    if (sample.count == UINT32_MAX || (sample.count && sample.pc_mode != pc_mode)) {
        ++native_dropped;
        return;
    }
    sample.pc_mode = pc_mode;
    ++sample.count;
    ++bank.samples;
    if (native_window_enabled) {
        ++sample.window;
        ++native_window_samples[cpu];
    }
}

// The busiest rows, the first one first. Behind the last one stands UINT_MAX.
static std::array<unsigned, native_top_limit> native_top_rows(const NativeCpuSamples& bank, bool window = false) {
    std::array<unsigned, native_top_limit> ranks;
    ranks.fill(UINT_MAX);
    if (!bank.rows) {
        return ranks;
    }
    const auto samples = [&](unsigned row) { return window ? bank.rows[row].window : bank.rows[row].count; };
    for (unsigned row = 0; row < bank.count; ++row) {
        if (!samples(row)) {
            continue;
        }
        unsigned candidate = row;
        for (unsigned& rank : ranks) {
            if (rank == UINT_MAX) {
                rank = candidate;
                break;
            }
            const auto candidate_count = samples(candidate);
            const auto ranked_count = samples(rank);
            if (candidate_count > ranked_count || (candidate_count == ranked_count && candidate < rank)) {
                std::swap(candidate, rank);
            }
        }
    }
    return ranks;
}

static const char* mode_name(const NativeRowSample& sample) {
    return sample.pc_mode & 1u ? "Thumb" : "ARM";
}

static unsigned address(const NativeRowSample& sample) {
    return static_cast<unsigned>(sample.pc_mode & ~1u);
}

static void report_native_samples() {
    const uint64_t total = native_samples[0].samples + native_samples[1].samples;
    const unsigned available = native_samples[0].rows && native_samples[1].rows;
    std::fprintf(stderr, "DEV_NATIVE_ENTRY_SAMPLE available=%u total=%llu dropped=%llu\n", available,
                 static_cast<unsigned long long>(total), static_cast<unsigned long long>(native_dropped));
    for (unsigned cpu = 0; cpu < native_samples.size(); ++cpu) {
        const auto& bank = native_samples[cpu];
        std::fprintf(stderr, "DEV_NATIVE_ENTRY_SAMPLE cpu=%u rows=%u samples=%llu\n", cpu, bank.count,
                     static_cast<unsigned long long>(bank.samples));
        const auto ranks = native_top_rows(bank);
        for (unsigned i = 0; i < ranks.size() && ranks[i] != UINT_MAX; ++i) {
            const unsigned row = ranks[i];
            const auto& sample = bank.rows[row];
            std::fprintf(stderr, "DEV_NATIVE_ENTRY_TOP cpu=%u rank=%u row=%u pc=%08x mode=%s samples=%u\n", cpu, i + 1,
                         row, address(sample), mode_name(sample), static_cast<unsigned>(sample.count));
        }
    }
}

// The busiest functions since the last report: they explain a slow stretch without a run of their own.
static void report_native_window() {
    for (unsigned cpu = 0; cpu < native_samples.size(); ++cpu) {
        auto& bank = native_samples[cpu];
        if (!bank.rows) {
            continue;
        }
        std::fprintf(stderr, "DEV_NATIVE_ENTRY_WINDOW frame=%llu cpu=%u samples=%llu\n",
                     static_cast<unsigned long long>(last_frame), cpu,
                     static_cast<unsigned long long>(native_window_samples[cpu]));
        const auto ranks = native_top_rows(bank, true);
        for (unsigned i = 0; i < native_window_limit && ranks[i] != UINT_MAX; ++i) {
            const auto& sample = bank.rows[ranks[i]];
            std::fprintf(stderr, "DEV_NATIVE_ENTRY_WINDOW_TOP frame=%llu cpu=%u rank=%u pc=%08x mode=%s samples=%u\n",
                         static_cast<unsigned long long>(last_frame), cpu, i + 1, address(sample), mode_name(sample),
                         static_cast<unsigned>(sample.window));
        }
        for (unsigned row = 0; row < bank.count; ++row) {
            bank.rows[row].window = 0;
        }
        native_window_samples[cpu] = 0;
    }
}

uint64_t dev_perf_clock() {
    return enabled ? now_ns() : 0;
}

void dev_perf_add(unsigned category, uint64_t begin) {
    if (enabled && begin && category < DEV_PERF_COUNT) {
        const uint64_t elapsed = now_ns() - begin;
        work[category] += elapsed;
        if (dev_perf_cpu_enabled && (category == DEV_PERF_2D || category == DEV_PERF_3D)) {
            render_total_ns += elapsed;
        }
    }
}

void dev_perf_cpu_begin(unsigned cpu) {
    if (!dev_perf_cpu_enabled) {
        return;
    }
    cpu_current = cpu;
    if (--cpu_until) {
        return;
    }
    cpu_until = cpu_interval();
    cpu_pending = {};
    cpu_pending.turn = cpu_stamp();
    dev_perf_cpu_active = 1;
}

void dev_perf_cpu_phase_begin(unsigned phase) {
    if (!dev_perf_cpu_active) {
        return;
    }
    if (phase >= DEV_CPU_PHASE_COUNT || (cpu_pending.open & (1u << phase))) {
        cpu_pending.invalid = true;
        return;
    }
    cpu_pending.starts[phase] = cpu_stamp();
    cpu_pending.open |= 1u << phase;
    if (phase == DEV_CPU_DEVICE && dev_perf_cpu_device_enabled) {
        cpu_pending.device_section = DEV_DEVICE_TIMER;
        cpu_pending.device_start = cpu_pending.starts[phase];
    }
}

// Adds the time of the device part that ends here.
static void cpu_device_finish(CpuStamp end) {
    uint64_t net = 0;
    if (!cpu_duration(cpu_pending.device_start, end, net)) {
        cpu_pending.invalid = true;
    } else {
        cpu_pending.device_sections[cpu_pending.device_section] += net;
    }
}

void dev_perf_cpu_device_next(unsigned section) {
    if (!dev_perf_cpu_active || !dev_perf_cpu_device_enabled) {
        return;
    }
    if (!(cpu_pending.open & (1u << DEV_CPU_DEVICE)) || section <= cpu_pending.device_section ||
        section >= DEV_DEVICE_COUNT) {
        cpu_pending.invalid = true;
        return;
    }
    const CpuStamp end = cpu_stamp();
    cpu_device_finish(end);
    cpu_pending.device_section = section;
    cpu_pending.device_start = end;
}

void dev_perf_cpu_phase_end(unsigned phase) {
    if (!dev_perf_cpu_active) {
        return;
    }
    if (phase >= DEV_CPU_PHASE_COUNT || !(cpu_pending.open & (1u << phase))) {
        cpu_pending.invalid = true;
        return;
    }
    uint64_t net = 0;
    const CpuStamp end = cpu_stamp();
    if (phase == DEV_CPU_DEVICE && dev_perf_cpu_device_enabled) {
        cpu_device_finish(end);
    }
    if (!cpu_duration(cpu_pending.starts[phase], end, net)) {
        cpu_pending.invalid = true;
    } else {
        cpu_pending.ns[phase] += net;
    }
    cpu_pending.open &= ~(1u << phase);
}

static void cpu_drop_active() {
    if (dev_perf_cpu_active) {
        ++cpu_dropped;
        dev_perf_cpu_active = 0;
    }
}

// The parts of the device work must add up to the whole of it.
static bool device_sections_add_up() {
    uint64_t sum = 0;
    for (uint64_t ns : cpu_pending.device_sections) {
        sum += ns;
    }
    return sum == cpu_pending.ns[DEV_CPU_DEVICE];
}

void dev_perf_cpu_end(unsigned path) {
    if (!dev_perf_cpu_enabled) {
        return;
    }
    if (cpu_current >= 2 || path >= DEV_CPU_PATH_COUNT) {
        cpu_drop_active();
        return;
    }
    CpuStats& stats = cpu_stats[cpu_current][path];
    ++stats.turns;
    if (!dev_perf_cpu_active) {
        return;
    }
    const CpuStamp end = cpu_stamp();
    dev_perf_cpu_active = 0;
    uint64_t turn = 0;
    const auto& ns = cpu_pending.ns;
    const uint64_t attributed = ns[DEV_CPU_DEVICE] + ns[DEV_CPU_SELECT] + ns[DEV_CPU_NATIVE_FN];
    if (cpu_pending.invalid || cpu_pending.open || !cpu_duration(cpu_pending.turn, end, turn) ||
        ns[DEV_CPU_BYTES] > ns[DEV_CPU_SELECT] || attributed > turn ||
        (dev_perf_cpu_device_enabled && !device_sections_add_up())) {
        ++cpu_dropped;
        return;
    }
    if (dev_perf_cpu_device_enabled) {
        for (unsigned i = 0; i < DEV_DEVICE_COUNT; ++i) {
            stats.device_sections[i] += cpu_pending.device_sections[i];
        }
    }
    ++stats.samples;
    stats.turn_ns += turn;
    stats.render_ns += end.render - cpu_pending.turn.render;
    stats.device_ns += ns[DEV_CPU_DEVICE];
    stats.select_ns += ns[DEV_CPU_SELECT];
    stats.bytes_ns += ns[DEV_CPU_BYTES];
    stats.native_ns += ns[DEV_CPU_NATIVE_FN];
    stats.residual_ns += turn - attributed;
}

void dev_perf_pacing(uint64_t actual, uint64_t requested) {
    if (enabled) {
        work[DEV_PERF_SLEEP] += actual;
        if (actual > requested) {
            overshoot += actual - requested;
        }
    }
}

void dev_perf_painted(uint64_t frame) {
    if (!enabled) {
        return;
    }
    const uint64_t now = now_ns();
    ++paints;
    if (frame && frame != last_painted_frame) {
        ++unique_paints;
        last_painted_frame = frame;
    }
    if (last_paint && now - last_paint > max_gap) {
        max_gap = now - last_paint;
    }
    last_paint = now;
}

static double ms(uint64_t ns) {
    return double(ns) / 1e6;
}

static void report_work(uint64_t now) {
    const uint64_t duration = now - last_report;
    // Painting is a part of the window's time.
    const uint64_t attributed = work[DEV_PERF_2D] + work[DEV_PERF_3D] + work[DEV_PERF_WINDOW] + work[DEV_PERF_SLEEP];
    std::fprintf(stderr,
                 "DEV_PERF elapsed=%.6f seconds=%.6f frame=%llu guest_frames=%llu paints=%llu unique_paints=%llu "
                 "repaints=%llu max_paint_gap_ms=%.3f render2d_ms=%.3f render3d_ms=%.3f window_ms=%.3f paint_ms=%.3f "
                 "sleep_ms=%.3f overshoot_ms=%.3f other_ms=%.3f\n",
                 double(now - epoch) / 1e9, double(duration) / 1e9, static_cast<unsigned long long>(last_frame),
                 static_cast<unsigned long long>(last_frame - report_frame), static_cast<unsigned long long>(paints),
                 static_cast<unsigned long long>(unique_paints),
                 static_cast<unsigned long long>(paints - unique_paints), ms(max_gap), ms(work[DEV_PERF_2D]),
                 ms(work[DEV_PERF_3D]), ms(work[DEV_PERF_WINDOW]), ms(work[DEV_PERF_PAINT]), ms(work[DEV_PERF_SLEEP]),
                 ms(overshoot), ms(duration > attributed ? duration - attributed : 0));
}

static void report_cpu_path(unsigned cpu, unsigned path) {
    static const char* const names[] = {"native", "dma", "halt", "gx", "irq_enter", "irq_return", "stop"};
    const CpuStats& stats = cpu_stats[cpu][path];
    if (!stats.turns) {
        return;
    }
    std::fprintf(stderr,
                 "DEV_CPU_SAMPLE cpu=%u path=%s turns=%llu samples=%llu sampled_nonrender_ms=%.6f "
                 "excluded_render_ms=%.6f device_ms=%.6f selection_total_ms=%.6f "
                 "selection_exclusive_ms=%.6f valid_bytes_ms=%.6f native_fn_ms=%.6f residual_ms=%.6f\n",
                 cpu, names[path], static_cast<unsigned long long>(stats.turns),
                 static_cast<unsigned long long>(stats.samples), ms(stats.turn_ns), ms(stats.render_ns),
                 ms(stats.device_ns), ms(stats.select_ns), ms(stats.select_ns - stats.bytes_ns), ms(stats.bytes_ns),
                 ms(stats.native_ns), ms(stats.residual_ns));
    if (dev_perf_cpu_device_enabled && stats.samples) {
        const auto& sections = stats.device_sections;
        std::fprintf(stderr,
                     "DEV_CPU_DEVICE_SAMPLE cpu=%u path=%s samples=%llu timer_ms=%.6f math_spi_ms=%.6f "
                     "raster_rtc_wifi_ms=%.6f video_audio_ms=%.6f card_ms=%.6f geometry_irq_ms=%.6f\n",
                     cpu, names[path], static_cast<unsigned long long>(stats.samples), ms(sections[DEV_DEVICE_TIMER]),
                     ms(sections[DEV_DEVICE_MATH_SPI]), ms(sections[DEV_DEVICE_RASTER_RTC_WIFI]),
                     ms(sections[DEV_DEVICE_VIDEO_AUDIO]), ms(sections[DEV_DEVICE_CARD]),
                     ms(sections[DEV_DEVICE_GEOMETRY_IRQ]));
    }
}

static void report_cpu_samples() {
    for (unsigned cpu = 0; cpu < 2; ++cpu) {
        for (unsigned path = 0; path < DEV_CPU_PATH_COUNT; ++path) {
            report_cpu_path(cpu, path);
        }
    }
    std::fprintf(stderr, "DEV_CPU_SAMPLE dropped=%llu\n", static_cast<unsigned long long>(cpu_dropped));
    // A report can come in the middle of a turn: cpu_pending and render_total_ns go on.
    cpu_stats = {};
    cpu_dropped = 0;
}

static void report_frame_times() {
    std::fprintf(
        stderr, "DEV_PERF_FRAMES frame=%llu max_frame_ms=%.3f over_16_7ms=%llu over_25ms=%llu over_33ms=%llu\n",
        static_cast<unsigned long long>(last_frame), ms(frame_max), static_cast<unsigned long long>(frame_over[0]),
        static_cast<unsigned long long>(frame_over[1]), static_cast<unsigned long long>(frame_over[2]));
}

static void report(uint64_t now) {
    report_work(now);
    if (dev_perf_cpu_enabled) {
        report_cpu_samples();
    }
    if (native_window_enabled) {
        report_native_window();
    }
    report_frame_times();
    clear_frame_times();
    last_report = now;
    report_frame = last_frame;
    clear_report();
}

void dev_perf_frame(uint64_t frame) {
    constexpr uint64_t second = 1000000000u;
    if (!enabled) {
        return;
    }
    last_frame = frame;
    const uint64_t now = now_ns();
    const uint64_t took = now > frame_stamp ? now - frame_stamp : 0;
    frame_stamp = now;
    if (took > frame_max) {
        frame_max = took;
    }
    for (size_t i = 0; i < frame_limits.size(); ++i) {
        frame_over[i] += took > frame_limits[i];
    }
    if (now - last_report >= second) {
        report(now);
    }
}

void dev_perf_stop() {
    if (enabled) {
        cpu_drop_active();
        report(now_ns());
        enabled = false;
    }
    if (dev_perf_native_enabled) {
        report_native_samples();
    }
    dev_perf_cpu_enabled = dev_perf_cpu_active = dev_perf_cpu_device_enabled = dev_perf_native_enabled =
        native_window_enabled = 0;
    native_samples = {};
    native_dropped = 0;
}

// IVALICE_DEV_TIME_SAMPLE. It must stay last because it includes windows.h.
#include "dev_time_sample.inc"
