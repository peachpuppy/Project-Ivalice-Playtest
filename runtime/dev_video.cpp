// The imitated DS video hardware: it counts the lines of the picture, has the 2D engines draw them, and answers the
// game's reads and writes of the video registers. It also composes the 16:9 and the sharper picture for the window.
// The main loop drives it with dev_video_time; the window asks for each finished picture.
#include "dev_video.h"
#include "dev_video_registers.hpp"
#include "dev_video_resume.hpp"
#include "dev_job_resume.hpp"
#include "dev_sort_resume.hpp"
#include "dev_optimize_resume.hpp"
#include "dev_fitting_resume.hpp"
#include "dev_battle_unit_resume.hpp"
#include "dev_dispatch_resume.hpp"
#include "dev_bazaar_resume.hpp"
#include "dev_territory_resume.hpp"
#include "dev_shop_resume.hpp"
#include "dev_pub_resume.hpp"
#include "dev_page_resume.hpp"
#include "dev_geometry_resume.hpp"
#include "dev_geometry.h"
#include "dev_perf.h"
#include "dev_frame_profile.h"
#include "gpu2d.h"
#include "gpu3d.h"
#include "vram.h"
#include "dev_snapshot.h"
#include "dev_effect_bg.hpp"
#include "dev_scaled_composite.hpp"
#include "dev_story_edge.hpp"
#include "dev_wide_gate.hpp"
#include "dev_title_wide.hpp"
#include "dev_top_edge.hpp"
#include "dev_full_over.hpp"
#include "dev_scene_room.hpp"
#include "dev_roster_floor.hpp"
#include "dev_two_screen_scene.hpp"
#include "host_profile.h"
#include "emu_profile.h"

extern "C" {
#include "frame_bmp.h"
#include "dev_raster.h"
}

#include <filesystem>
#include <cstdio>
#include <cstring>
#include <vector>
#include <chrono>
#include <cstdlib>
#include <string>
#include <algorithm>
#include <limits>

using namespace video_registers;

// One DS screen.
static constexpr unsigned ds_columns = 256;
static constexpr unsigned ds_rows = 192;
static constexpr unsigned upper_screen = 0;
static constexpr unsigned lower_screen = 1;

static constexpr unsigned widest_picture = 448;
static constexpr uint32_t rgb_mask = 0xffffff; // of a 0x00RRGGBB pixel

// One picture of the DS takes 263 lines of 2130 system ticks each. The first 192 lines are visible.
static constexpr unsigned ticks_per_line = 2130;
static constexpr unsigned lines_per_picture = 263;
// Every 256th line looks whether the program has reached its time limit.
static constexpr unsigned time_check_mask = 255;
// At this tick of a line, shortly before the horizontal blank, the 2D renderer reads the registers for it.
static constexpr unsigned latch_tick = 1584;
// Lines at which the 3D engine does something: it finishes the picture being shown, and it starts the next one.
static constexpr unsigned finish_3d_line = 144;
static constexpr unsigned start_3d_line = 215;
// The registers are remembered in the middle of the picture: a fade then has the value most rows were drawn with.
static constexpr unsigned middle_row = 96;

static uint16_t power;
static uint16_t display3d;
static uint64_t system_ticks;
static uint64_t completed_frames;
static uint64_t next_video_edge;
static void (*hblank_callback)(void);
static void (*vblank_callback)(void);
static std::chrono::steady_clock::time_point started;
static double wall_seconds = 5.0;

// The settings of the program are environment values. An unset one gives an empty text.
static std::string read_setting(const char* variable) {
#ifdef _WIN32
    size_t size = 0;
    if (getenv_s(&size, nullptr, 0, variable) || !size || size > 32768) {
        return {};
    }
    std::vector<char> bytes(size);
    if (getenv_s(&size, bytes.data(), bytes.size(), variable)) {
        return {};
    }
    return bytes.data();
#else
    const char* value = std::getenv(variable);
    return value ? value : "";
#endif
}

// IVALICE_DEV_WIDE: 1 for 16:9, or an even width. The 3D engine then draws a wider view with pixels of the same size.
// The game still sees only the middle 256 columns.
static unsigned requested_wide_width() {
    constexpr unsigned width_16_by_9 = 342; // for 192 rows
    const std::string text = read_setting("IVALICE_DEV_WIDE");
    if (text.empty() || text == "0") {
        return ds_columns;
    }
    if (text == "1") {
        return width_16_by_9;
    }
    unsigned value = 0;
    for (char digit : text) {
        if (digit < '0' || digit > '9') {
            dev_fail("IVALICE_DEV_WIDE must be 1 or an even width 258..448");
        }
        value = value * 10u + static_cast<unsigned>(digit - '0');
        if (value > widest_picture) {
            break;
        }
    }
    if (value < ds_columns + 2 || value > widest_picture || (value & 1u)) {
        dev_fail("IVALICE_DEV_WIDE must be 1 or an even width 258..448");
    }
    return value;
}

static bool is_wide_gate_enabled() {
    static const bool enabled = [] {
        const std::string text = read_setting("IVALICE_DEV_WIDE_GATE");
        if (!text.empty() && text != "0" && text != "1") {
            dev_fail("IVALICE_DEV_WIDE_GATE must be 0 or 1");
        }
        return text != "0";
    }();
    return enabled;
}

// IVALICE_DEV_2D_WORKERS=1 to 4: how many threads draw the 2D lines. It changes no pixel: each line is drawn from its
// own copy of the registers, and the threads finish before the game may touch the video memory.
static unsigned requested_2d_workers() {
    const std::string text = read_setting("IVALICE_DEV_2D_WORKERS");
    if (text.empty()) {
        return 1u;
    }
    if (text.size() != 1 || text[0] < '1' || text[0] > '4') {
        dev_fail("IVALICE_DEV_2D_WORKERS must be 1 to 4");
    }
    return static_cast<unsigned>(text[0] - '0');
}

// IVALICE_DEV_2D_LATE=1: the 2D threads need not be finished at line 192. The main loop then only waits until every
// line has its 3D row, because the next 3D picture overwrites those. The threads finish at the latest before the game
// touches the video memory, before somebody looks at the picture, or at line 0. No pixel changes. The other half of
// this is in tools/prepare_dev_video_source.py.
bool nds_gpu2d_dev_late_drain() {
    static const bool late = [] {
        const std::string text = read_setting("IVALICE_DEV_2D_LATE");
        if (text.empty() || text == "0") {
            return false;
        }
        if (text != "1") {
            dev_fail("IVALICE_DEV_2D_LATE must be 0 or 1");
        }
        return true;
    }();
    return late;
}

// IVALICE_DEV_RENDER_SCALE=2 to 4: draws the 3D picture that many times as sharp (dev_render_scale.hpp). 1 is off.
unsigned dev_video_render_scale() {
    static const unsigned scale = [] {
        const std::string text = read_setting("IVALICE_DEV_RENDER_SCALE");
        const char* digit = text.c_str();
        if (!*digit) {
            return 1u;
        }
        if (digit[1] || digit[0] < '1' || digit[0] > '4') {
            dev_fail("IVALICE_DEV_RENDER_SCALE must be 1, 2, 3 or 4");
        }
        return static_cast<unsigned>(digit[0] - '0');
    }();
    return scale;
}

// For developers (IVALICE_DEV_RENDER_SCALE_CHECK=1): draws every picture that way at scale 1 and compares it with the
// game's.
static bool is_render_scale_checked() {
    static const bool is_on = read_setting("IVALICE_DEV_RENDER_SCALE_CHECK") == "1";
    return is_on;
}

// For developers (IVALICE_DEV_WIDE_2D_AUDIT=1): reports each full-width picture whose DS picture shows something the 3D
// rows do not explain. That is a layer of the 2D engine, and a picture made of 3D rows would lack it
// (audit_2d_picture).
static bool is_2d_audited() {
    static const bool is_on = [] {
        const char* text = std::getenv("IVALICE_DEV_WIDE_2D_AUDIT");
        return text && text[0] == '1' && !text[1];
    }();
    return is_on;
}

// For developers (IVALICE_DEV_ROSTER_FLOOR_CHECK=1): compares the floor that we draw with the game's.
static bool is_roster_floor_checked() {
    static const bool is_on = [] {
        const char* text = std::getenv("IVALICE_DEV_ROSTER_FLOOR_CHECK");
        return text && text[0] == '1' && !text[1];
    }();
    return is_on;
}

// For developers (IVALICE_DEV_SCENE_CHECK=1): builds the DS's own columns too and counts what differs from the two
// screens, and measures the line between the two halves. Sprites that lie on the scene differ by nature; everything
// else shows a mistake in our arithmetic.
static bool is_scene_checked() {
    static const bool is_on = [] {
        const char* text = std::getenv("IVALICE_DEV_SCENE_CHECK");
        return text && text[0] == '1' && !text[1];
    }();
    return is_on;
}

// What is remembered of each picture for its 16:9 version. The game never sees any of it. Everything with two places is
// kept for the last two pictures: the one being drawn (completed_frames & 1) and the finished one before it.
//
// The wide rows of the 3D picture, copied when the 2D engine fetches a row, so that both belong to the same picture.
static std::vector<uint32_t> wide_rows[2];
static unsigned wide_width = ds_columns;

// What dev_geometry_wide_scene, dev_geometry_stage_cards and so on said about the picture when it was drawn.
static unsigned terrain_polygons[2];
static unsigned stage_cards[2];
static scene_room::Room panel_room[2]; // the room it left for a taller panel
static roster_floor::Pieces roster_floor_pieces[2];
// The page the 16:9 rows were drawn for (dev_geometry_presented_mode).
static int presented_mode[2];

enum {
    unit_info_mode = dev_unit_info_mode,
    plain_roster_mode = dev_plain_roster_mode,
    dispatch_mode = dev_dispatch_mode
};

// The DS picture's own 3D rows, kept only for a full picture (dev_full_over.hpp).
static std::vector<uint32_t> ds_3d_rows[2];
static std::vector<uint32_t> page_under_help_rows[2]; // empty without an open Help box (dev_page_under_help.hpp)
static std::vector<uint32_t> top_rows_in_step[2]; // the first rows once more, or empty (dev_top_edge.hpp)
static int shifted_dial[2];
static int area_panel_top[2] = {-1, -1};
static bool has_moved_groups[2]; // parts of the picture were already moved to the 16:9 edges

// The main engine's brightness and blending registers. The side strips fade with the game's own picture.
static uint16_t master_brightness[2]{};

enum { kept_display, kept_blend, kept_fade }; // DISPCNT, BLDCNT with BLDALPHA in the upper half, BLDY

static uint32_t frame_registers[2][3]{};
// The game can only write a fade (BLDY), not read it, so the last value is remembered here. The sub engine's is not in
// the saved states: the next write brings it back.
static uint8_t main_fade;
static uint8_t sub_fade;
static int upper_light[2]{16, 16}; // dev_video_upper_light of the last two pictures

static dev_wide_effect::SpellLight spell_light;
static dev_wide_effect::LightRow light_rows[2][ds_rows];
static bool has_effect_light[2]{};
static bool effect_trace = false;
static bool track_effect = false;

// A summon over both DS screens (dev_two_screen_scene.hpp).
static two_screen_scene::Registers scene_registers; // of the picture being drawn
static two_screen_scene::Picture scene_picture;
static bool is_scene_picture; // the finished picture belongs to one
static bool scene_shown;      // and somebody looks at it in 16:9

// What a loaded state brought along: the side strips and the middle of its picture, and which picture that was.
static video_resume::Sides restored_sides;
static video_resume::Middle restored_middle;
static uint64_t restored_frame = 0;
static uint64_t window_picture_frame = 0;

// The place of the picture being drawn in everything that is kept for two pictures, and that of the finished one.
static unsigned drawing_slot() {
    return static_cast<unsigned>(completed_frames & 1u);
}

static unsigned finished_slot() {
    return static_cast<unsigned>((completed_frames - 1u) & 1u);
}

// One side strip of the 16:9 picture.
static unsigned side_width() {
    return (wide_width - ds_columns) / 2u;
}

// The game's own picture of one screen.
static const uint32_t* ds_picture(unsigned screen) {
    return nds_gpu2d_framebuffer(static_cast<int>(screen));
}

// Hands out a picture together with its width, if the caller wants to know it.
static const uint32_t* with_width(const uint32_t* picture, unsigned columns, unsigned* width) {
    if (width) {
        *width = columns;
    }
    return picture;
}

// The type that %llu wants on every system.
static unsigned long long printable(uint64_t number) {
    return number;
}

// The parts of this file, one subject each. They share the variables above.
#include "dev_video_wide.inc"
#include "dev_video_page_parts.inc"
#include "dev_video_scaled.inc"
#include "dev_video_scene.inc"
#include "dev_video_checks.inc"
#include "dev_video_captures.inc"
#include "dev_video_access.inc"
#include "dev_video_states.inc"

void dev_video_set_hblank_callback(void (*callback)(void)) {
    hblank_callback = callback;
}

void dev_video_set_vblank_callback(void (*callback)(void)) {
    vblank_callback = callback;
}

int dev_set_wall_seconds(unsigned seconds) {
    if (seconds > 7200) {
        return 0;
    }
    wall_seconds = seconds ? seconds : 5;
    return 1;
}

void dev_set_wall_unlimited() {
    wall_seconds = std::numeric_limits<double>::infinity();
}

double dev_wall_seconds() {
    return wall_seconds;
}

double dev_elapsed_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

void dev_video_exclude_host_pause(uint64_t nanoseconds) {
    if (nanoseconds > static_cast<uint64_t>(INT64_MAX)) {
        dev_fail("host pause duration overflow");
    }
    started += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds)));
}

uint64_t dev_video_frames() {
    return completed_frames;
}

const uint32_t* dev_video_presented_screen(unsigned screen) {
    return screen < 2 && completed_frames ? nds_gpu2d_framebuffer(static_cast<int>(screen)) : nullptr;
}

static void reset_2d_renderer_threads() {
    nds_gpu2d_set_threaded(true, requested_2d_workers());
    nds_gpu2d_set_adaptive_workers(0);
    nds_gpu2d_set_direct_present(false);
    // A row that is still to come must not be fetched from a 3D engine that is being replaced.
    if (dev_geometry_rows_deferred()) {
        nds_gpu2d_drain(NDS_GPU2D_FENCE_FRAME);
    }
}

void dev_video_reset() {
    hblank_callback = nullptr;
    vblank_callback = nullptr;
    dev_perf_reset();
    started = std::chrono::steady_clock::now();
    next_video_edge = 0;
    system_ticks = completed_frames = 0;
    render_xpos = 0;
    captured_visible = captured_checkpoint = false;
    forget_loaded_picture();
    configure_frame_samples();
    reset_effect_light();
    is_scene_picture = scene_shown = false;
    scene_registers = {};
    power = display3d = 0;
    reset_2d_renderer_threads();
    nds_vram_reset();
    dev_geometry_reset();
    reset_picture_width();
    nds_gpu2d_reset();
    nds_gpu2d_start_frame();
}

static void start_picture() {
    dev_geometry_frame();
    nds_gpu2d_start_frame();
    // The beam of light in the opening counts too (screen_layer_active). LightRow::supported() still looks whether the
    // picture is built in the way we know.
    const unsigned slot = drawing_slot();
    has_effect_light[slot] =
        track_effect && (dev_geometry_wide_effect_active() != 0 || dev_geometry_screen_layer_active() != 0 ||
                         dev_wide_effect::LightRow::layout_now(scene_shown));
    if (effect_trace && has_effect_light[slot] != has_effect_light[finished_slot()]) {
        std::fprintf(stderr, "DEV_EFFECT_BOUNDARY next_frame=%llu active=%d\n", printable(completed_frames + 1u),
                     has_effect_light[slot]);
    }
    if (has_effect_light[slot]) {
        spell_light.frame();
    }
}

// The last visible line is drawn. Everybody who wants the picture must read it here, before the 3D engine goes on.
static void finish_picture() {
    const uint64_t started_at = dev_perf_clock();
    const DevFprofMark mark = dev_fprof_enter();
    nds_gpu2d_vblank();
    nds_gpu2d_finish_frame();
    dev_fprof_leave(DEV_FPROF_RENDER2D, mark);
    dev_perf_add(DEV_PERF_2D, started_at);
    ++completed_frames;

    finish_scene_picture();
    if (effect_trace && has_effect_light[finished_slot()]) {
        verify_effect_light();
    }
    if (wide_width > ds_columns && is_wide_gate_enabled()) {
        wide_gate_update();
        if (is_2d_audited()) {
            audit_2d_picture();
        }
    }
    capture_visible_if_requested();
    if (sample_next < sample_count && completed_frames == sample_frames[sample_next]) {
        capture_sample_frame();
    }
    if (vblank_callback) {
        vblank_callback();
    }
    if (is_render_scale_checked()) {
        dev_geometry_scaled_check();
    }
    dev_geometry_raster(ds_rows);
    dev_perf_frame(completed_frames);
}

static void remember_registers(unsigned slot) {
    master_brightness[slot] = static_cast<uint16_t>(nds_gpu2d_read(main_engine + video_registers::master_bright, 2));
    frame_registers[slot][kept_display] = nds_gpu2d_read(main_engine, 4);
    frame_registers[slot][kept_blend] = nds_gpu2d_read(main_engine + blend_control, 4);
    frame_registers[slot][kept_fade] = main_fade;
    upper_light[slot] = read_upper_light();
    read_scene_registers();
}

static void draw_row(unsigned y) {
    const uint64_t started_at = dev_perf_clock();
    const DevFprofMark mark = dev_fprof_enter();
    const unsigned slot = drawing_slot();
    dev_wide_effect::LightRow& light = light_rows[slot][y];
    if (has_effect_light[slot]) {
        const unsigned width = scene_shown ? static_cast<unsigned>(two_screen_scene::width) : wide_width;
        // The game's own picture has the light in the middle already. Only the checks compare ours with it.
        const bool with_middle = effect_trace || is_2d_audited() || is_scene_checked();
        light.capture(spell_light, width, with_middle, scene_shown);
    }
    if (effect_trace) {
        report_light_row(light, y);
    }
    if (y == middle_row) {
        remember_registers(slot);
    }
    nds_gpu2d_render_scanline(static_cast<int>(y));
    dev_fprof_leave(DEV_FPROF_RENDER2D, mark);
    dev_perf_add(DEV_PERF_2D, started_at);
}

// Does what lies on this line between the last call and `ticks`: its beginning, the drawing of its row, and the start
// of its horizontal blank.
static void run_line(uint64_t line, uint64_t ticks) {
    const uint64_t start = line * ticks_per_line;
    const unsigned y = static_cast<unsigned>(line % lines_per_picture);
    const auto is_due = [ticks](uint64_t moment) { return moment > system_ticks && moment <= ticks; };
    if (is_due(start)) {
        dev_geometry_time(start * 2);
        if (y == 0) {
            start_picture();
        }
        if (y == finish_3d_line || y == start_3d_line) {
            dev_geometry_raster(y);
        }
        if (y == ds_rows) {
            finish_picture();
        }
    }
    if (y >= ds_rows) {
        return;
    }
    if (start <= UINT64_MAX - latch_tick && is_due(start + latch_tick)) {
        dev_geometry_time((start + latch_tick) * 2);
        draw_row(y);
    }
    if (hblank_callback && start <= UINT64_MAX - DEV_ARM9_HBLANK_TICK && is_due(start + DEV_ARM9_HBLANK_TICK)) {
        hblank_callback();
    }
}

// The next moment at which this line has something to do, or 0 if every call has to look: a line that checks the time
// limit does so on every call.
static uint64_t next_edge_after(uint64_t ticks) {
    const uint64_t line = ticks / ticks_per_line;
    if (!(line & time_check_mask)) {
        return 0;
    }
    const unsigned phase = static_cast<unsigned>(ticks % ticks_per_line);
    unsigned edge = ticks_per_line;
    if (line % lines_per_picture < ds_rows) {
        if (phase < latch_tick) {
            edge = latch_tick;
        } else if (phase < DEV_ARM9_HBLANK_TICK) {
            edge = DEV_ARM9_HBLANK_TICK;
        }
    }
    const unsigned delta = edge - phase;
    return ticks > UINT64_MAX - delta ? UINT64_MAX : ticks + delta;
}

// Moves the video clock forward. The 3D engine counts in cycles of the ARM9, which are half as long.
void dev_video_time(uint64_t ticks) {
    if (ticks <= system_ticks) {
        return;
    }
    // The main loop calls this all the time, mostly with nothing to do.
    if (ticks < next_video_edge) {
        dev_geometry_time(ticks * 2);
        system_ticks = ticks;
        return;
    }
    const uint64_t last = ticks / ticks_per_line;
    for (uint64_t line = system_ticks / ticks_per_line; line <= last; ++line) {
        if (!(line & time_check_mask) && dev_elapsed_seconds() >= dev_wall_seconds()) {
            dev_fail("wall time limit");
        }
        run_line(line, ticks);
    }
    next_video_edge = next_edge_after(ticks);
    dev_geometry_time(ticks * 2);
    system_ticks = ticks;
}

void dev_video_shutdown() {
    report_scaled_pictures();
    report_effect_light();
    report_wide_pictures();
    report_audited_view();
    report_full_pictures();
    dev_geometry_backdrop_report();
    dev_perf_stop();
    report_2d_workers();
    nds_gpu2d_shutdown_workers();
    dev_geometry_shutdown();
}
