// What a saved state keeps of the video: the clock, the registers and what is needed to show the same picture again.
// Part of dev_video.cpp.

static roster_floor::Pieces restored_floor; // of the saved picture; empty where it had none

static void forget_loaded_picture() {
    restored_frame = window_picture_frame = 0;
    restored_sides.data.clear();
    restored_middle = {};
    video_resume::map_strip = {};
    video_resume::turn_strip.expect(0);
    job_resume::transition = {};
    battle_unit_resume::field = {};
    sort_resume::prompt = {};
    optimize_resume::prompt = {};
    fitting_resume::back = {};
    dispatch_resume::overview = {};
    dispatch_resume::board = {};
    restored_floor = {};
    page_resume::record = {};
    page_resume::item_list = {};
    page_resume::under_message = {};
    page_resume::floor = {};
    page_resume::cards = {};
    geometry_resume::cards.clear();
    bazaar_resume::title = {};
    shop_resume::stock = {};
    pub_resume::covered_button = {};
}

static void take_loaded_floor() {
    restored_floor = {};
    const auto words = page_resume::floor.take(page_resume::Kind::floor, completed_frames);
    if (words.size() == page_resume::words_in<roster_floor::Pieces> && !restored_sides.data.empty()) {
        page_resume::from_words(words, restored_floor);
    }
}

const roster_floor::Pieces& dev_video_restored_floor() {
    return restored_floor;
}

// What the picture on the screen needs: the side strips, behind them one part of the page that is open, and last the
// middle and the request for the next picture, if one of the two is not the game's own. Each page adds something only
// if it is the open one. Behind all that come the parts of dev_page_resume.hpp.
static std::vector<uint32_t> save_sides() {
    std::vector<uint32_t> sides;
    if (!completed_frames) {
        return sides;
    }
    const bool is_ours = window_picture_frame == completed_frames;
    if (is_ours) {
        uint32_t flags = dev_geometry_save_hud();
        if (video_resume::turn_strip.settled_frame == completed_frames) {
            flags |= video_resume::settled_queue;
        } else {
            const auto strip = video_resume::map_strip.flags(completed_frames);
            flags |= video_resume::with_panel_row(strip, dev_video_area_panel_top());
        }
        sides = video_resume::save(wide_picture, wide_width, flags);
        unsigned floor_width = 0;
        const auto* floor = job_resume::transition.menu_slot ? dev_video_roster_floor(&floor_width) : nullptr;
        job_resume::transition.append(sides, completed_frames, dev_video_presented_ui_mode(), wide_picture, wide_width,
                                      floor_width == wide_width ? floor : nullptr,
                                      &page_under_help_rows[finished_slot()]);
        if (dev_video_presented_ui_mode() == dev_battle_unit_mode) {
            battle_unit_resume::field.append(sides, wide_picture, wide_width);
        }
        sort_resume::prompt.append(sides, completed_frames);
        optimize_resume::prompt.append(sides, completed_frames);
        fitting_resume::back.append(sides, completed_frames);
        shop_resume::stock.append(sides, completed_frames);
        pub_resume::covered_button.append(sides, completed_frames);
    }
    // These pages can also lie over a 4:3 picture, which has no side strips to save.
    dispatch_resume::overview.append(sides, completed_frames);
    bazaar_resume::title.append(sides, completed_frames);
    if (!is_ours && geometry_resume::page_request == dispatch_mode) {
        dispatch_resume::Board::save(sides, dev_video_dispatch_board);
    }
    if (is_ours) {
        video_resume::Middle::append(sides, wide_picture, wide_width, ds_picture(lower_screen),
                                     static_cast<uint32_t>(dev_video_presented_ui_mode()),
                                     static_cast<uint32_t>(geometry_resume::page_request));
    }
    if (is_ours) {
        if (auto cards = dev_geometry_save_cards(); !cards.empty()) {
            page_resume::cards.remember(page_resume::Kind::cards, completed_frames, std::move(cards));
            page_resume::cards.append(sides, completed_frames);
        }
    }
    const roster_floor::Pieces& floor = roster_floor_pieces[finished_slot()];
    if (is_ours && floor.any()) {
        page_resume::floor.remember(page_resume::Kind::floor, completed_frames, page_resume::to_words(floor));
        page_resume::floor.append(sides, completed_frames);
    }
    page_resume::under_message.append(sides, completed_frames);
    page_resume::item_list.append(sides, completed_frames);
    page_resume::record.append(sides, completed_frames);
    return sides;
}

// Each page looks whether the part behind the side strips is its own, takes it, and says how much is left without it.
static void load_sides(const void* loaded, size_t size) {
    const size_t edges = video_resume::valid_width(wide_width) ? video_resume::words(wide_width) * sizeof(uint32_t) : 0;
    size_t left = page_resume::record.read(loaded, size, completed_frames);
    left = page_resume::item_list.read(loaded, left, completed_frames);
    left = page_resume::under_message.read(loaded, left, completed_frames);
    left = page_resume::floor.read(loaded, left, completed_frames);
    left = page_resume::cards.read(loaded, left, completed_frames);
    geometry_resume::cards = page_resume::cards.take(page_resume::Kind::cards, completed_frames);
    left = dispatch_resume::board.read(loaded, left, completed_frames);
    left = restored_middle.read(loaded, left, edges, completed_frames);
    left = job_resume::transition.read(loaded, left, edges, completed_frames);
    left = battle_unit_resume::field.read(loaded, left, edges, completed_frames);
    left = sort_resume::prompt.read(loaded, left, edges, completed_frames);
    left = optimize_resume::prompt.read(loaded, left, edges, completed_frames);
    left = fitting_resume::back.read(loaded, left, edges, completed_frames);
    left = shop_resume::stock.read(loaded, left, edges, completed_frames);
    left = pub_resume::covered_button.read(loaded, left, edges);
    left = dispatch_resume::overview.read(loaded, left, edges, completed_frames);
    left = bazaar_resume::title.read(loaded, left, edges, completed_frames);
    left = territory_resume::skip_old_sheet(loaded, left, edges);
    restored_sides.load(loaded, left, wide_width);
    if (restored_sides.data.empty()) {
        restored_middle = {};
        job_resume::transition = {};
        battle_unit_resume::field = {};
        sort_resume::prompt = {};
        optimize_resume::prompt = {};
        fitting_resume::back = {};
        shop_resume::stock = {};
        pub_resume::covered_button = {};
        // There are side strips, but not for this width. If there are none, these pages lie over a 4:3 picture and
        // stay.
        if (left) {
            dispatch_resume::overview = {};
            bazaar_resume::title = {};
        }
    }
    take_loaded_floor();
    dev_geometry_load_hud(restored_sides.hud());
    restored_frame = completed_frames;
    video_resume::map_strip.expect(restored_sides.settled_map(), completed_frames);
    video_resume::turn_strip.expect(restored_sides.has_settled_queue() ? completed_frames : 0);
    window_picture_frame = 0;
}

// Outside a summon the "scene" part of a saved state holds the side strips and whatever the open page needs to come
// back without a jump. During a summon it holds both halves of that picture (snapshot_scene). Its size tells which one
// it is.
static void snapshot_sides(DevSnap* snap) {
    std::vector<uint32_t> sides;
    if (dev_snap_saving(snap)) {
        sides = save_sides();
    }
    const void* loaded = nullptr;
    const size_t size = dev_snap_vblob(snap, "scene", sides.data(), sides.size() * sizeof(uint32_t), &loaded);
    if (!dev_snap_saving(snap)) {
        load_sides(loaded, size);
    }
}

static void snapshot_scene(DevSnap* snap) {
    DEV_SNAP(snap, is_scene_picture);
    DEV_SNAP(snap, scene_shown);
    if (!scene_shown) {
        snapshot_sides(snap);
        return;
    }
    two_screen_scene::Picture::Kept& kept = scene_picture.kept();
    const void* loaded = nullptr;
    const size_t size = dev_snap_vblob(snap, "scene", &kept, sizeof(kept), &loaded);
    if (dev_snap_saving(snap)) {
        return;
    }
    forget_loaded_picture();
    dev_geometry_load_hud(0);
    if (size != sizeof(kept)) {
        dev_snap_fail(snap, "snapshot: the kept halves of the summon are missing");
    }
    scene_picture.start();
    std::memcpy(&scene_picture.kept(), loaded, size);
}

// Saved states (dev_snapshot.h): the video clock and the registers kept in this file. dev_snapshot_video.cpp stores the
// video memory and both 2D engines. The names in quotes are those in the file; a renamed variable keeps its old one
// there.
void dev_video_snapshot(DevSnap* snap) {
    DEV_SNAP(snap, power);
    DEV_SNAP(snap, display3d);
    DEV_SNAP(snap, system_ticks);
    DEV_SNAP(snap, completed_frames);
    DEV_SNAP(snap, next_video_edge);
    DEV_SNAP(snap, render_xpos);
    DEV_SNAP(snap, captured_visible);
    DEV_SNAP_NAMED(snap, "frame_master", master_brightness);
    DEV_SNAP_NAMED(snap, "frame_regs", frame_registers);
    DEV_SNAP_NAMED(snap, "bldy_shadow", main_fade);
    DEV_SNAP_NAMED(snap, "effect_frame", has_effect_light);
    snapshot_scene(snap);
}

// One word of the file's header remembers the decision between 4:3 and 16:9, so that a loaded state does not start with
// that of the scene we just left. Older files have a zero there. From the lowest bit: 16:9, black stage, 16:9 because
// of the black stage, and five bits for the covered pictures in a row.
static constexpr uint32_t display_tag = 0x57470100u;
static constexpr uint32_t display_tag_mask = 0xffffff00u;
static_assert(wide_gate_rule::hold <= 32);

uint32_t dev_video_snapshot_display() {
    if (wide_width <= ds_columns || !is_wide_gate_enabled() || wide_gate < 0) {
        return 0;
    }
    return display_tag | unsigned(wide_gate) | (unsigned(gate_rule.stage_on) << 1) |
           (unsigned(gate_rule.stage_opened) << 2) | (gate_rule.streak << 3);
}

// What we knew about this picture before the load describes another one, even if its number is the same.
static void forget_page_facts(unsigned slot) {
    presented_mode[slot] = 0;
    panel_room[slot] = {};
    shifted_dial[slot] = 0;
    area_panel_top[slot] = restored_sides.panel_top();
    has_moved_groups[slot] = false;
    roster_floor_pieces[slot] = restored_floor;
    page_under_help_rows[slot].clear();
    top_rows_in_step[slot].clear();
}

static void restore_width_decision(uint32_t display) {
    const unsigned streak = (display >> 3) & 31u;
    const bool is_known = (display & display_tag_mask) == display_tag && streak < wide_gate_rule::hold;
    gate_rule.wide = is_known ? int(display & 1u) : -1;
    gate_rule.streak = is_known ? streak : 0;
    gate_rule.dim = 0; // it counts a few pictures at most and is not stored
    gate_rule.stage_on = is_known && (display & 2u);
    gate_rule.stage_opened = is_known && (display & 4u);
    // The side strips still belong to the scene before. Measure only the next picture.
    wide_gate_frame = completed_frames;
    std::fprintf(stderr, "DEV_VIDEO_GATE_RESTORED frame=%llu gate=%d streak=%u\n", printable(completed_frames),
                 wide_gate, gate_rule.streak);
}

int dev_video_restored_request(void) {
    if (dispatch_resume::board.ready(completed_frames)) {
        return dispatch_mode;
    }
    return restored_frame ? static_cast<int>(restored_middle.request) : 0;
}

// Called when the whole state is loaded.
void dev_video_snapshot_loaded(uint32_t display) {
    if (restored_frame && wide_width > ds_columns) {
        forget_page_facts((restored_frame - 1u) & 1u);
    }
    if (scene_shown) {
        scene_picture.draw_only_kept();
        scene_picture.set_middle(ds_picture(upper_screen), ds_picture(lower_screen));
        scene_picture.show_drawn();
    }
    if (wide_width > ds_columns && is_wide_gate_enabled()) {
        restore_width_decision(display);
    }
    // Captures ordered for earlier pictures are left out. One for exactly this picture is still made.
    while (sample_next < sample_count && sample_frames[sample_next] < completed_frames) {
        ++sample_next;
    }
    if (sample_next < sample_count && sample_frames[sample_next] == completed_frames) {
        capture_sample_frame();
    }
}
