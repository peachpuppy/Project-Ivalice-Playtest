// The 16:9 version of the lower screen: the wide rows of the 3D picture at the sides, the game's own picture in the
// middle. Also decides whether a picture is shown in 16:9 or in 4:3. Part of dev_video.cpp.

// The 3D engine writes six bits each of red, green and blue, and the transparency in the top byte. The result is
// 0x00RRGGBB.
static uint32_t rgb_from_3d(uint32_t colour) {
    const uint32_t red = colour & 63u;
    const uint32_t green = (colour >> 8) & 63u;
    const uint32_t blue = (colour >> 16) & 63u;
    return ((red << 2 | red >> 4) << 16) | ((green << 2 | green >> 4) << 8) | (blue << 2 | blue >> 4);
}

// These run for every pixel of a picture. As calls they would cost time that a picture does not have.
#ifdef _MSC_VER
#define FOR_EVERY_PIXEL static __forceinline
#else
#define FOR_EVERY_PIXEL static inline __attribute__((always_inline))
#endif

// A pixel of the 3D picture as 0x00RRGGBB, with the fades as they were in the middle of the picture in `slot`. The DS
// can fade single layers (the 3D picture is layer 0) and the finished screen. This has to round exactly as the DS does,
// because many callers look for the result in the DS picture. During a fade they would not find it otherwise.
FOR_EVERY_PIXEL uint32_t faded_3d(uint32_t pixel, unsigned slot) {
    return full_over::shown_rgb(pixel, frame_registers[slot][kept_blend], frame_registers[slot][kept_fade],
                                master_brightness[slot]);
}

// What a pixel of the 3D picture looks like on the screen when nothing covers it: with the light of an effect on it,
// and faded.
static uint32_t present_3d(uint32_t pixel, unsigned column, unsigned y, unsigned slot) {
    const uint32_t lit = has_effect_light[slot] ? light_rows[slot][y].combine(pixel, column) : pixel;
    return faded_3d(lit, slot);
}

static bool is_display_off(unsigned slot) {
    return wide_gate_rule::display_off(frame_registers[slot][kept_display]);
}

// What the 3D engine knows about the whole picture. It is asked at the first row.
static void remember_page(unsigned slot) {
    terrain_polygons[slot] = dev_geometry_wide_scene();
    stage_cards[slot] = dev_geometry_stage_cards();
    const int presented = dev_geometry_presented_mode();
    presented_mode[slot] = scene_room::mode_of(presented);
    panel_room[slot] = scene_room::room_of(presented);
    roster_floor_pieces[slot] = dev_geometry_roster_floor();
    shifted_dial[slot] = dev_geometry_shifted_dial();
    area_panel_top[slot] = dev_geometry_area_panel_top();
    has_moved_groups[slot] = dev_geometry_ui_groups(nullptr) != 0;
}

static void remember_ds_row(std::vector<uint32_t>& picture, const uint32_t* row, int y) {
    picture.resize(ds_columns * ds_rows);
    std::copy_n(row, ds_columns, picture.data() + static_cast<size_t>(y) * ds_columns);
}

// They are ready last, so they are fetched with the last row.
static void remember_top_rows(unsigned slot, int y) {
    std::vector<uint32_t>& kept = top_rows_in_step[slot];
    if (y == 0) {
        kept.clear();
    }
    if (y == static_cast<int>(ds_rows) - 1) {
        unsigned rows = 0;
        const uint32_t* first = dev_geometry_top_rows_in_step(wide_width, &rows);
        kept.assign(first, first + static_cast<size_t>(rows) * wide_width);
    }
}

static void remember_wide_row(std::vector<uint32_t>& rows, int y) {
    std::memcpy(rows.data() + static_cast<size_t>(y) * wide_width, dev_geometry_wide_line(y),
                wide_width * sizeof(uint32_t));
}

static void remember_wide_rows(unsigned slot, int y) {
    std::vector<uint32_t>& rows = wide_rows[slot];
    if (rows.size() != static_cast<size_t>(wide_width) * ds_rows) {
        return;
    }
    if (!dev_geometry_wide_rows_come_last()) {
        remember_wide_row(rows, y);
    } else if (y == static_cast<int>(ds_rows) - 1) {
        for (int row = 0; row <= y; ++row) {
            remember_wide_row(rows, row);
        }
    }
}

static void remember_row(int y) {
    const unsigned slot = drawing_slot();
    remember_wide_rows(slot, y);
    if (y == 0) {
        remember_page(slot);
    }
    remember_top_rows(slot, y);
    if (const uint32_t* row = dev_geometry_page_under_help_line(y)) {
        remember_ds_row(page_under_help_rows[slot], row, y);
    } else {
        page_under_help_rows[slot].clear();
    }
    if (presented_mode[slot] == dev_full_picture_mode || is_2d_audited()) {
        remember_ds_row(ds_3d_rows[slot], dev_geometry_line(y), y);
    }
}

// The 2D engine asks here for the row of the 3D picture that belongs to the one it draws.
const uint32_t* nds_gpu3d_line(int y) {
    if (!dev_geometry_enabled()) {
        if ((nds_gpu2d_read(main_engine, 4) & shows_3d_mask) == shows_3d) {
            dev_fail("3D layer unsupported");
        }
        return nullptr;
    }
    if (wide_width > ds_columns && y >= 0 && y < static_cast<int>(ds_rows)) {
        remember_row(y);
    }
    return dev_geometry_line(y);
}

// Which width the picture has. The game frames its scenes for 256 columns: its cameras stop at the edge of the map, and
// dialogue boxes sit at the old edges. Where a side strip would show the emptiness beyond the map, the 16:9 picture
// looks cut off, and the game's own 4:3 picture is shown instead. dev_wide_gate.hpp has the rule; this file measures
// the picture for it. IVALICE_DEV_WIDE_GATE=0 always shows 16:9, to compare.
static wide_gate_rule::Gate gate_rule;
static const int& wide_gate = gate_rule.wide; // -1 not decided, 0 shows 4:3, 1 shows 16:9
static unsigned strip_cover[2];               // how much of the left and right strip is drawn, in percent
static uint64_t wide_gate_frame;
static uint64_t narrow_pictures;
static uint64_t width_changes;
static bool is_stage_dark = false;

int dev_video_wide_effect_visible() {
    return wide_gate == 1 || !is_wide_gate_enabled();
}

static void wide_gate_reset() {
    gate_rule.reset();
    wide_gate_frame = 0;
    narrow_pictures = width_changes = 0;
}

// How much of each side strip is drawn. Drawn means: not transparent and not black. The widened backdrop counts,
// because the game's own sky beyond the edge of the map is a finished picture.
static void measure_side_strips(const std::vector<uint32_t>& rows) {
    constexpr uint32_t colour_bits = 0x3f3f3f;
    const unsigned margin = side_width();
    unsigned covered[2]{};
    const auto is_drawn = [&rows](size_t i) {
        const uint32_t pixel = rows[i];
        return (pixel >> 24) && (pixel & colour_bits);
    };
    for (unsigned y = 0; y < ds_rows; ++y) {
        const size_t row = static_cast<size_t>(y) * wide_width;
        for (unsigned x = 0; x < margin; ++x) {
            covered[0] += is_drawn(row + x);
            covered[1] += is_drawn(row + wide_width - 1u - x);
        }
    }
    const unsigned strip = margin * ds_rows;
    strip_cover[0] = covered[0] * 100u / strip;
    strip_cover[1] = covered[1] * 100u / strip;
}

struct Darkness {
    unsigned dark = 0;
    unsigned samples = 0;

    bool is_at_least(unsigned percent) const { return dark * 100u >= samples * percent; }
};

// Looks at every seventh pixel, which meets all columns.
static Darkness measure_darkness(const uint32_t* picture) {
    constexpr uint32_t bright_bits = 0xe0e0e0;
    Darkness found;
    for (unsigned i = 0; i < ds_columns * ds_rows; i += 7u, ++found.samples) {
        found.dark += (picture[i] & bright_bits) == 0u;
    }
    return found;
}

static bool is_all_black(const uint32_t* picture) {
    return std::all_of(picture, picture + ds_columns * ds_rows,
                       [](uint32_t pixel) { return (pixel & rgb_mask) == 0u; });
}

// For captures without a window (IVALICE_DEV_WIDE_HUD_HEADLESS=1): move the parts at the edges outwards whenever the
// picture is 16:9, as the window does. The window's rules for single pages are not applied.
static void move_hud_without_window() {
    static const bool is_on = read_setting("IVALICE_DEV_WIDE_HUD_HEADLESS") == "1";
    if (is_on) {
        dev_geometry_set_ui_shift(wide_gate == 1 ? side_width() : 0u);
    }
}

static void report_registers(unsigned slot, const Darkness& darkness) {
    static const bool is_on = read_setting("IVALICE_DEV_WIDE_REG_TRACE") == "1";
    if (is_on) {
        std::fprintf(stderr, "DEV_WIDE_REGS frame=%llu dispcnt=%08x bld=%08x bldy=%04x master=%04x dark=%u\n",
                     printable(completed_frames), frame_registers[slot][kept_display],
                     frame_registers[slot][kept_blend], frame_registers[slot][kept_fade], master_brightness[slot],
                     darkness.dark * 100u / darkness.samples);
    }
}

static void report_width_change(bool is_between_scenes) {
    static int reported = -2;
    if (wide_gate == reported) {
        return;
    }
    reported = wide_gate;
    std::fprintf(stderr, "DEV_VIDEO_WIDE_GATE_SWITCH frame=%llu gate=%d cover_left=%u%% cover_right=%u%% boundary=%d\n",
                 printable(completed_frames), wide_gate, strip_cover[0], strip_cover[1], is_between_scenes ? 1 : 0);
}

// Measures the finished picture and decides between 4:3 and 16:9. The window and the captures both ask; only the first
// call for a picture does something.
static void wide_gate_update() {
    if (wide_gate_frame == completed_frames) {
        return;
    }
    wide_gate_frame = completed_frames;
    if (is_scene_picture) {
        gate_rule.scene_shown(); // a summon over both screens is not a picture of the battle
        return;
    }
    const unsigned slot = finished_slot();
    measure_side_strips(wide_rows[slot]);
    const uint32_t* native = ds_picture(lower_screen);
    const Darkness darkness = measure_darkness(native);
    is_stage_dark = darkness.is_at_least(60);

    wide_gate_rule::Frame picture;
    picture.world = terrain_polygons[slot];
    picture.cards = stage_cards[slot];
    picture.left = strip_cover[0];
    picture.right = strip_cover[1];
    picture.dark60 = is_stage_dark;
    picture.boundary = darkness.is_at_least(97); // between two scenes the screen is black, or nearly so
    picture.black = picture.boundary && is_all_black(native);
    picture.full = presented_mode[slot] == dev_full_picture_mode;
    picture.empty = wide_gate_rule::empty_light(native);
    width_changes += gate_rule.update(picture);
    narrow_pictures += wide_gate == 0;

    move_hud_without_window();
    report_registers(slot, darkness);
    report_width_change(picture.boundary);
}

// The sprites over a full picture, read once per picture, right after it is complete.
static full_over::Sprites full_sprites;
static uint64_t full_sprites_frame = UINT64_MAX;
static uint64_t full_counts_frame = UINT64_MAX;
static full_over::Counts full_counts;

static void read_full_sprites(unsigned slot) {
    if (full_sprites_frame == completed_frames) {
        return;
    }
    full_sprites_frame = completed_frames;
    const uint8_t* sprites = nds_vram_renderer_oam(0);
    const uint8_t* palette = nds_vram_renderer_palette(0);
    std::array<uint16_t, 256> colors{};
    if (palette) {
        std::memcpy(colors.data(), palette + 512, sizeof colors);
    }
    full_sprites.read(
        sprites && palette ? frame_registers[slot][kept_display] : 0u, sprites, colors.data(),
        [](unsigned offset) { return static_cast<unsigned>(nds_vram_read_obj(0, offset, 1)) & 255u; },
        nds_gpu2d_read(main_engine + layer_control, 2) & 3u, static_cast<int>(side_width()));
}

// Captures and the window can ask for the same picture. It is counted only once.
static void count_full_picture_row(const full_over::Counts& row, unsigned y) {
    if (full_counts_frame == completed_frames) {
        return;
    }
    static uint64_t kept = 0;
    static uint64_t reports = 0;
    constexpr unsigned max_reports = 400;
    full_counts.sprite += row.sprite;
    full_counts.kept += row.kept;
    kept += row.kept;
    if (y < ds_rows - 1) {
        return;
    }
    if (kept && reports++ < max_reports) {
        std::fprintf(stderr, "DEV_FULL_OVER_KEPT frame=%llu px=%llu\n", printable(completed_frames), printable(kept));
    }
    kept = 0;
    full_counts_frame = completed_frames;
}

// A full picture keeps the DS sprites.
static void write_full_picture_row(uint32_t* destination, const uint32_t* native, const uint32_t* wide, unsigned margin,
                                   unsigned y, unsigned slot) {
    read_full_sprites(slot);
    const uint32_t* original = ds_3d_rows[slot].data() + static_cast<size_t>(y) * ds_columns;
    const uint32_t blend = frame_registers[slot][kept_blend];
    const auto shown = [slot, y](uint32_t pixel, unsigned column) { return present_3d(pixel, column, y, slot); };
    const auto plain = [slot](uint32_t pixel) { return full_over::plain_rgb(pixel, master_brightness[slot]); };
    full_over::Counts row;
    full_over::write_row(destination, native, original, wide, margin, static_cast<int>(y), full_sprites, blend, row,
                         shown, plain);
    count_full_picture_row(row, y);
}

static std::vector<uint32_t> wide_picture;
static uint64_t wide_pictures;
static uint64_t fallback_pictures[NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT];

// The side strips show the 3D picture. Where that is empty, they repeat the nearest pixel of the game's own picture.
static void write_side_strips(uint32_t* destination, const uint32_t* source, const uint32_t* wide, unsigned y,
                              unsigned slot) {
    const unsigned margin = side_width();
    const bool is_off = is_display_off(slot);
    for (unsigned x = 0; x < margin; ++x) {
        const unsigned right = wide_width - 1 - x;
        destination[x] = !is_off && (wide[x] >> 24) ? present_3d(wide[x], x, y, slot) : source[0];
        destination[right] =
            !is_off && (wide[right] >> 24) ? present_3d(wide[right], right, y, slot) : source[ds_columns - 1];
    }
}

// The middle keeps the game's own picture. Only the unit views and full pictures replace it.
static void write_wide_rows(unsigned screen, const uint32_t* native) {
    const unsigned slot = finished_slot();
    const unsigned margin = side_width();
    const int mode = presented_mode[slot];
    const bool has_3d_page = screen == lower_screen && !is_display_off(slot);
    const bool is_full_picture =
        has_3d_page && mode == dev_full_picture_mode && ds_3d_rows[slot].size() == ds_columns * ds_rows;
    // The Dispatch page is not among them: its own drawing is only shown on the card.
    const bool is_unit_view = mode == unit_info_mode || mode == plain_roster_mode || mode == dev_bare_scene_mode ||
                              mode == dev_battle_unit_mode;
    const bool replace_middle = has_3d_page && is_unit_view;
    wide_picture.resize(static_cast<size_t>(wide_width) * ds_rows);
    for (unsigned y = 0; y < ds_rows; ++y) {
        const uint32_t* source = native + static_cast<size_t>(y) * ds_columns;
        const uint32_t* wide = wide_rows[slot].data() + static_cast<size_t>(y) * wide_width;
        uint32_t* destination = wide_picture.data() + static_cast<size_t>(y) * wide_width;
        write_side_strips(destination, source, wide, y, slot);
        if (is_full_picture) {
            write_full_picture_row(destination, source, wide, margin, y, slot);
            continue;
        }
        const auto shown = [slot, y](uint32_t pixel, unsigned column) { return present_3d(pixel, column, y, slot); };
        scaled_composite::write_center(destination, source, wide, margin, replace_middle, shown);
    }
}

// The DS draws the map pieces at the upper edge one row too low (dev_top_edge.hpp). In the 16:9 picture they join the
// rest of the map: every pixel that shows the 3D picture as it is gets the colour of the drawing that is in step.
static void write_top_rows_in_step() {
    const unsigned slot = finished_slot();
    const std::vector<uint32_t>& in_step = top_rows_in_step[slot];
    if (presented_mode[slot] != 0 || is_display_off(slot)) {
        return;
    }
    const auto shown = [slot](uint32_t pixel, unsigned x, unsigned y) { return present_3d(pixel, x, y, slot); };
    const size_t rows = in_step.size() / wide_width;
    top_edge::write_rows(wide_picture.data(), wide_rows[slot].data(), in_step.data(), wide_width, rows, shown);
}

// The 2D renderer can widen a picture itself. `reason` tells why it did not: it only counts its reasons, so the count
// that has moved is the answer.
struct RendererPicture {
    const uint32_t* pixels = nullptr;
    uint16_t width = ds_columns;
    unsigned reason = NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT;
};

static RendererPicture widen_in_renderer(unsigned screen) {
    RendererPicture picture;
    NdsGpu2dProfile before{};
    NdsGpu2dProfile after{};
    nds_gpu2d_profile(&before);
    picture.pixels = nds_gpu2d_adaptive_framebuffer(static_cast<int>(screen), &picture.width);
    nds_gpu2d_profile(&after);
    for (unsigned i = 0; i < NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT; ++i) {
        if (after.adaptive_fallback_frames[i] != before.adaptive_fallback_frames[i]) {
            picture.reason = i;
            ++fallback_pictures[i];
        }
    }
    return picture;
}

static const uint32_t* compose_wide(unsigned screen, unsigned* width, bool check_exit) {
    const RendererPicture widened = widen_in_renderer(screen);
    if (widened.reason == NDS_GPU2D_ADAPTIVE_ENGINE_B) {
        // The sub engine has no 3D picture. While the game resets itself the screen is one light colour, and that can
        // fill the width.
        if (screen == lower_screen && wide_gate == 1) {
            wide_picture.resize(static_cast<size_t>(wide_width) * ds_rows);
            if (wide_gate_rule::fill_empty_light(ds_picture(lower_screen), wide_picture.data(), wide_width)) {
                return with_width(wide_picture.data(), wide_width, width);
            }
        }
        return with_width(widened.pixels, widened.width, width);
    }
    // The renderer's own picture stretches the text into the right strip, so ours is used in any case.
    const uint32_t* native = ds_picture(screen);
    write_wide_rows(screen, native);
    if (screen == lower_screen) {
        write_top_rows_in_step();
    }
    if (check_exit && !story_edge::side(wide_picture.data(), wide_width)) {
        return with_width(native, ds_columns, width);
    }
    ++wide_pictures;
    return with_width(wide_picture.data(), wide_width, width);
}

// The first picture after loading a state. Its 3D picture is not there any more, but the state has kept the side
// strips, and the middle where it was not the game's own.
static const uint32_t* present_restored(unsigned* width, bool is_for_window) {
    const uint32_t* native = ds_picture(lower_screen);
    if (is_wide_gate_enabled() && wide_gate != 1) {
        return with_width(native, ds_columns, width);
    }
    restored_sides.draw(native, wide_width, wide_picture);
    if (restored_middle.draw(completed_frames, wide_picture, wide_width)) {
        const unsigned slot = finished_slot();
        const int mode = static_cast<int>(restored_middle.mode);
        presented_mode[slot] = scene_room::mode_of(mode);
        panel_room[slot] = scene_room::room_of(mode);
    }
    // Only a saved roster that nothing covered can be marked as ready for the Jobs card.
    if (is_for_window && job_resume::transition.draw_center(completed_frames, wide_picture, wide_width)) {
        presented_mode[finished_slot()] = job_resume::unit_view;
    }
    if (wide_picture.empty()) {
        return with_width(native, ds_columns, width);
    }
    return with_width(wide_picture.data(), wide_width, width);
}

// The lower screen when it may be 4:3 or 16:9.
static const uint32_t* present_decided(unsigned* width, bool is_for_window) {
    wide_gate_update();
    // A dialogue box over a black screen slides in and out at the edge of the picture. There a black screen looks like
    // the end of a scene, and the width would change on the way. The 3D engine learns two pictures late that it should
    // move the box, so this follows the box that is already drawn. The decision itself stays as it is.
    const unsigned slot = finished_slot();
    const uint32_t* native = ds_picture(lower_screen);
    static const bool has_hud = read_setting("IVALICE_DEV_LAYOUT") == "single-hud";
    const bool check_dialogue =
        is_for_window && has_hud && is_stage_dark && !presented_mode[slot] && !shifted_dial[slot];
    if (check_dialogue && !has_moved_groups[slot]) {
        if (const int edge = story_edge::side(native, ds_columns)) {
            wide_picture.resize(static_cast<size_t>(wide_width) * ds_rows);
            story_edge::place(wide_picture.data(), wide_width, native, edge);
            return with_width(wide_picture.data(), wide_width, width);
        }
    }
    const bool check_exit = check_dialogue && has_moved_groups[slot] && !wide_gate;
    if (!wide_gate && !check_exit) {
        return with_width(native, ds_columns, width);
    }
    return compose_wide(lower_screen, width, check_exit);
}

static const uint32_t* present_wide(unsigned screen, unsigned* width, bool is_for_window) {
    if (screen > lower_screen || !completed_frames) {
        return with_width(nullptr, ds_columns, width);
    }
    if (!dev_geometry_enabled() || wide_width <= ds_columns) {
        return with_width(ds_picture(screen), ds_columns, width);
    }
    if (screen == lower_screen && completed_frames == restored_frame) {
        return present_restored(width, is_for_window);
    }
    if (screen == lower_screen && is_wide_gate_enabled()) {
        return present_decided(width, is_for_window);
    }
    return compose_wide(screen, width, false);
}

const uint32_t* dev_video_presented_wide(unsigned screen, unsigned* width) {
    return present_wide(screen, width, false);
}

const uint32_t* dev_video_window_wide(unsigned* width) {
    const auto* picture = present_wide(1u, width, true);
    window_picture_frame = picture && picture == wide_picture.data() ? completed_frames : 0;
    const auto& background = job_resume::transition.background;
    const auto* lower = completed_frames == restored_frame + 1 ? dev_video_presented_screen(lower_screen) : nullptr;
    if (window_picture_frame && background.draw(completed_frames, wide_width, wide_picture, lower)) {
        const auto slot = finished_slot();
        presented_mode[slot] = job_resume::unit_view;
        panel_room[slot] = {};
    }
    if (window_picture_frame && battle_unit_resume::field.draw(completed_frames, wide_width, wide_picture)) {
        presented_mode[finished_slot()] = dev_battle_unit_mode;
    }
    return picture;
}

static void reset_picture_width() {
    for (auto& rows : top_rows_in_step) {
        rows.clear(); // they have the old width
    }
    const unsigned requested = requested_wide_width();
    if (requested <= ds_columns) {
        wide_width = ds_columns;
        return;
    }
    if (!dev_geometry_enabled()) {
        dev_fail("IVALICE_DEV_WIDE needs the software 3D build");
    }
    dev_geometry_set_width(requested);
    std::fprintf(stderr, "DEV_VIDEO_WIDE width=%u\n", dev_geometry_width());
    wide_width = dev_geometry_width();
    wide_gate_reset();
    for (auto& rows : wide_rows) {
        rows.assign(static_cast<size_t>(wide_width) * ds_rows, 0u);
    }
}

static void report_wide_pictures() {
    if (wide_width <= ds_columns) {
        return;
    }
    std::fprintf(stderr, "DEV_VIDEO_WIDE_PRESENT own=%llu", printable(wide_pictures));
    for (unsigned i = 0; i < NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT; ++i) {
        if (fallback_pictures[i]) {
            std::fprintf(stderr, " %s=%llu", nds_gpu2d_adaptive_fallback_name(i), printable(fallback_pictures[i]));
        }
    }
    std::fprintf(stderr, "\n");
    if (wide_gate >= 0) {
        std::fprintf(stderr, "DEV_VIDEO_WIDE_GATE shown_4x3=%llu switches=%llu\n", printable(narrow_pictures),
                     printable(width_changes));
    }
}

static void report_full_pictures() {
    if (full_counts_frame != UINT64_MAX) {
        std::fprintf(stderr, "DEV_FULL_OVER sprite_px=%llu kept_px=%llu\n", printable(full_counts.sprite),
                     printable(full_counts.kept));
    }
}
