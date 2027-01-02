// A summon that fills both DS screens (dev_two_screen_scene.hpp): when one is running, and its 16:9 picture.
// Part of dev_video.cpp.

// A summon over both DS screens (dev_two_screen_scene.hpp).
static two_screen_scene::Engine read_engine(uint32_t base, uint8_t fade) {
    two_screen_scene::Engine engine;
    engine.display = nds_gpu2d_read(base, 4);
    engine.blend = static_cast<uint16_t>(nds_gpu2d_read(base + blend_control, 2));
    engine.master = static_cast<uint16_t>(nds_gpu2d_read(base + video_registers::master_bright, 2));
    engine.fade = fade;
    return engine;
}

// Called in the middle of the picture: the start bit of the capture is only there while it runs.
static void read_scene_registers() {
    scene_registers.main = read_engine(main_engine, main_fade);
    scene_registers.sub = read_engine(sub_engine, sub_fade);
    scene_registers.capture = nds_gpu2d_read(main_engine + capture_control, 4);
    scene_registers.main_above = (power & main_engine_above) != 0;
}

static void report_scene_check() {
    std::array<unsigned, 2> different{};
    for (int row = 0; row < two_screen_scene::rows; ++row) {
        const int half = row / two_screen_scene::half_rows;
        const uint32_t* screen =
            nds_gpu2d_framebuffer(half) + row % two_screen_scene::half_rows * two_screen_scene::ds_width;
        const uint32_t* ours = scene_picture.drawn() + row * two_screen_scene::width + two_screen_scene::side_width;
        for (int x = 0; x < two_screen_scene::ds_width; ++x) {
            different[static_cast<size_t>(half)] += ((screen[x] ^ ours[x]) & rgb_mask) != 0;
        }
    }
    std::fprintf(stderr, "DEV_TWO_SCREEN_CHECK frame=%llu upper=%u lower=%u main_above=%d\n",
                 printable(completed_frames), different[0], different[1], scene_registers.main_above ? 1 : 0);
}

// A row of the wider 3D picture with the light of BG3 on it, or nullptr while the 3D engine draws the normal width.
static const uint32_t* lit_scene_row(int y) {
    static std::array<uint32_t, two_screen_scene::width> lit;
    const uint32_t* row = dev_geometry_scene_line(y);
    const unsigned slot = finished_slot();
    if (!row || !has_effect_light[slot]) {
        return row;
    }
    const dev_wide_effect::LightRow& light = light_rows[slot][y];
    for (unsigned x = 0; x < lit.size(); ++x) {
        lit[x] = light.combine(row[x], x);
    }
    return lit.data();
}

static void finish_and_report_step() {
    using two_screen_scene::Step;
    const Step on_the_ds = two_screen_scene::step_between_halves(scene_picture.drawn());
    scene_picture.finish();
    const Step shown = two_screen_scene::step_between_halves(scene_picture.pixels());
    std::fprintf(stderr, "DEV_TWO_SCREEN_STEP frame=%llu ds=%.2f shown=%.2f ds_brightness=%.2f shown_brightness=%.2f\n",
                 printable(completed_frames), on_the_ds.pixels, shown.pixels, on_the_ds.brightness, shown.brightness);
}

// Called when a picture is finished and the 3D engine still has its rows.
static void finish_scene_picture() {
    const bool was_shown = scene_shown;
    is_scene_picture = two_screen_scene::is_scene(scene_registers, is_scene_picture);
    scene_shown = is_scene_picture && dev_geometry_shows_scenes();
    dev_geometry_set_scene(scene_shown);
    if (scene_shown != was_shown) {
        std::fprintf(stderr, "DEV_TWO_SCREEN_SCENE on=%d frame=%llu\n", scene_shown ? 1 : 0,
                     printable(completed_frames));
    }
    if (!scene_shown) {
        return;
    }
    if (!was_shown) {
        scene_picture.start();
    }
    if (is_scene_checked()) {
        scene_picture.add(scene_registers, lit_scene_row, two_screen_scene::all_columns);
        report_scene_check();
    } else {
        scene_picture.add(scene_registers, lit_scene_row, two_screen_scene::both_sides);
    }
    scene_picture.set_middle(ds_picture(upper_screen), ds_picture(lower_screen));
    if (is_scene_checked()) {
        finish_and_report_step();
    } else {
        scene_picture.finish();
    }
}

const uint32_t* dev_video_two_screen_scene(unsigned* width, unsigned* height) {
    if (!scene_shown) {
        return nullptr;
    }
    *width = two_screen_scene::width;
    *height = two_screen_scene::rows;
    return scene_picture.pixels();
}
