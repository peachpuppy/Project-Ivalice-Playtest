// Test captures of the two screens and the extra pictures requested for diagnostics.
// Part of dev_video.cpp, so that it reads the same completed picture as the window.

static bool captured_visible;
static bool captured_checkpoint;
static constexpr unsigned max_samples = 8;
static uint64_t sample_frames[max_samples];
static unsigned sample_count;
static unsigned sample_next;
static std::string sample_directory;

static void save_framebuffer(const char* directory, bool diagnostics = true);

static bool is_digit(char letter) {
    return letter >= '0' && letter <= '9';
}

// The setting is a list of picture numbers with commas between them.
static void read_sample_frames(const std::string& text) {
    size_t offset = 0;
    while (offset < text.size()) {
        if (sample_count == max_samples || !is_digit(text[offset])) {
            dev_fail("invalid frame samples");
        }
        uint64_t frame = 0;
        do {
            const unsigned digit = static_cast<unsigned>(text[offset] - '0');
            if (frame > (UINT64_MAX - digit) / 10u) {
                dev_fail("invalid frame samples");
            }
            frame = frame * 10u + digit;
            ++offset;
        } while (offset < text.size() && is_digit(text[offset]));
        if (!frame) {
            dev_fail("invalid frame samples");
        }
        sample_frames[sample_count++] = frame;
        const bool is_at_end = offset == text.size();
        if (!is_at_end && (text[offset++] != ',' || offset == text.size())) {
            dev_fail("invalid frame samples");
        }
    }
}

// By hand, because GCC warns about the bounds when std::sort gets such a small array.
static void sort_sample_frames() {
    for (unsigned i = 1; i < sample_count; ++i) {
        const uint64_t frame = sample_frames[i];
        unsigned place = i;
        while (place && sample_frames[place - 1] > frame) {
            sample_frames[place] = sample_frames[place - 1];
            --place;
        }
        sample_frames[place] = frame;
    }
    for (unsigned i = 1; i < sample_count; ++i) {
        if (sample_frames[i] == sample_frames[i - 1]) {
            dev_fail("duplicate frame sample");
        }
    }
}

static void configure_frame_samples() {
    sample_count = sample_next = 0;
    sample_directory.clear();
    const std::string text = read_setting("IVALICE_DEV_CAPTURE_FRAMES");
    if (text.empty()) {
        return;
    }
    sample_directory = read_setting("IVALICE_DEV_CAPTURE_FRAME_DIR");
    if (sample_directory.empty()) {
        dev_fail("frame sample directory required");
    }
    read_sample_frames(text);
    sort_sample_frames();
    if (!std::filesystem::create_directory(sample_directory)) {
        dev_fail("frame sample output must be fresh");
    }
}

static void capture_sample_frame() {
    ++sample_next; // Do not retry file output during failure diagnostics.
    const auto out = std::filesystem::path(sample_directory) / ("frame-" + std::to_string(completed_frames));
    dev_video_capture_presented(out.string().c_str());
    std::fprintf(stderr, "DEV_SAMPLE_FRAME_CAPTURED frame=%llu\n", printable(completed_frames));
}

void dev_video_capture_checkpoint_if_requested() {
    dev_perf_stop(); // Exclude checkpoint file output from final host-work sample.
    if (captured_checkpoint || !completed_frames) {
        return;
    }
    const std::string directory = read_setting("IVALICE_DEV_CHECKPOINT_FRAME_DIR");
    if (directory.empty()) {
        return;
    }
    captured_checkpoint = true; // Prevent recursion if diagnostic file output fails.
    dev_video_capture_presented(directory.c_str());
    std::fprintf(stderr, "DEV_CHECKPOINT_FRAME_CAPTURED frame=%llu\n", printable(completed_frames));
}

static void capture_visible_if_requested() {
    if (captured_visible || !(power & 1u)) {
        return;
    }
    const std::string directory = read_setting("IVALICE_DEV_FRAME_DIR");
    if (directory.empty()) {
        return;
    }
    bool varied = false;
    for (unsigned screen = 0; screen < 2 && !varied; ++screen) {
        const uint32_t* pixels = nds_gpu2d_framebuffer(static_cast<int>(screen));
        for (unsigned i = 1; i < ds_columns * ds_rows; ++i) {
            if (pixels[i] != pixels[0]) {
                varied = true;
                break;
            }
        }
    }
    if (!varied) {
        return;
    }
    dev_video_capture_presented(directory.c_str());
    captured_visible = true;
    std::fprintf(stderr, "DEV_VISIBLE_FRAME_CAPTURED frame=%llu\n", printable(completed_frames));
}

void dev_video_capture_presented(const char* directory) {
    if (!completed_frames) {
        dev_fail("no completed video frame");
    }
    save_framebuffer(directory);
}

void dev_video_capture_step_pair(const char* directory) {
    if (!completed_frames) {
        dev_fail("no completed video frame");
    }
    save_framebuffer(directory, false);
}

void dev_video_capture(const char* directory) {
    nds_gpu2d_start_frame();
    nds_gpu2d_render_frame();
    nds_gpu2d_vblank();
    nds_gpu2d_finish_frame();
    save_framebuffer(directory);
}

static void write_file(const std::filesystem::path& path, const std::vector<uint8_t>& contents) {
    FILE* file = nullptr;
#ifdef _WIN32
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0) {
        file = nullptr;
    }
#else
    file = std::fopen(path.c_str(), "wb");
#endif
    if (!file) {
        dev_fail("BMP open");
    }
    const auto written = std::fwrite(contents.data(), 1, contents.size(), file);
    const auto closed = std::fclose(file);
    if (written != contents.size() || closed) {
        dev_fail("BMP write");
    }
}

static void save_bmp(const std::filesystem::path& path, const uint32_t* pixels, unsigned width,
                     unsigned height = ds_rows) {
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4u);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
        rgba[4 * i] = static_cast<uint8_t>(pixels[i] >> 16);
        rgba[4 * i + 1] = static_cast<uint8_t>(pixels[i] >> 8);
        rgba[4 * i + 2] = static_cast<uint8_t>(pixels[i]);
        rgba[4 * i + 3] = 255;
    }
    const FrameRgba8 picture{rgba.data(), rgba.size(), width, height, width * 4u};
    const auto size = frame_bmp_size(&picture);
    if (size.status != FRAME_BMP_OK) {
        dev_fail("BMP size");
    }
    std::vector<uint8_t> encoded(size.size);
    if (frame_bmp_encode(&picture, encoded.data(), encoded.size()).status != FRAME_BMP_OK) {
        dev_fail("BMP encode");
    }
    write_file(path, encoded);
}

// The wide 3D picture without and with the light of an effect.
static void save_effect_pictures(const std::filesystem::path& out) {
    const unsigned slot = finished_slot();
    const auto& original = wide_rows[slot];
    std::vector<uint32_t> raw(original.size());
    std::vector<uint32_t> expected(original.size());
    for (unsigned y = 0; y < ds_rows; ++y) {
        const auto& light = light_rows[slot][y];
        for (unsigned x = 0; x < wide_width; ++x) {
            const unsigned i = y * wide_width + x;
            raw[i] = rgb_from_3d(original[i]);
            expected[i] = rgb_from_3d(light.combine(original[i], x));
        }
        if (!y) {
            std::fprintf(stderr,
                         "DEV_EFFECT_ROW frame=%llu display=%08x blend=%04x alpha=%04x bg3=%04x master=%04x "
                         "ref=%d/%d pa=%d pc=%d supported=%d\n",
                         printable(completed_frames), light.display, light.blend, light.alpha, light.bg, light.master,
                         light.ref_x, light.ref_y, light.pa, light.pc, light.supported());
        }
    }
    save_bmp(out / "effect-raw.bmp", raw.data(), wide_width);
    save_bmp(out / "effect-predicted.bmp", expected.data(), wide_width);
}

// The lower screen as the window shows it in 16:9.
static void save_wide_picture(const std::filesystem::path& out) {
    unsigned width = ds_columns;
    const uint32_t* wide = dev_video_presented_wide(lower_screen, &width);
    if (wide && width > ds_columns) {
        save_bmp(out / "wide.bmp", wide, width);
    }
    if (has_effect_light[finished_slot()] && effect_trace) {
        save_effect_pictures(out);
    }
    std::fprintf(stderr, "DEV_VIDEO_WIDE_FRAME frame=%llu presented=%u gate=%d cover_left=%u%% cover_right=%u%%\n",
                 printable(completed_frames), width, wide_gate, strip_cover[0], strip_cover[1]);
}

// The same with the sharper 3D picture.
static void save_scaled_picture(const std::filesystem::path& out) {
    unsigned width = 0;
    unsigned height = 0;
    unsigned native_width = ds_columns;
    const uint32_t* native = dev_video_presented_wide(lower_screen, &native_width);
    const uint32_t* scaled = present_scaled(native, native_width, &width, &height, true);
    if (scaled) {
        save_bmp(out / "scaled.bmp", scaled, width, height);
    }
    if (scaled && !scaled_mask.empty()) {
        save_bmp(out / "scaled-mask.bmp", scaled_mask.data(), width / dev_video_render_scale());
    }
    std::fprintf(stderr, "DEV_RENDER_SCALE_PIXELS no_3d=%u not_equal=%u\n", pixels_without_3d, pixels_not_equal);
    std::fprintf(stderr, "DEV_RENDER_SCALE_FRAME frame=%llu scale=%u size=%ux%u\n", printable(completed_frames),
                 dev_video_render_scale(), width, height);
}

// Both DS screens, and with `diagnostics` every other picture that this program makes of them.
static void save_framebuffer(const char* directory, bool diagnostics) {
    std::filesystem::path out(directory);
    if (!std::filesystem::create_directory(out)) {
        dev_fail("capture output must be fresh");
    }
    save_bmp(out / "top.bmp", ds_picture(upper_screen), ds_columns);
    save_bmp(out / "bottom.bmp", ds_picture(lower_screen), ds_columns);
    // The interactive controller recycles exactly these two files in each slot.
    if (!diagnostics) {
        return;
    }
    if (scene_shown) {
        save_bmp(out / "scene.bmp", scene_picture.pixels(), two_screen_scene::width, two_screen_scene::rows);
        return;
    }
    if (wide_width > ds_columns && completed_frames) {
        save_wide_picture(out);
    }
    if (read_setting("IVALICE_DEV_SPRITE_DUMP") == "1") {
        dev_geometry_sprite_dump((out / "sprites.txt").string().c_str());
    }
    if (dev_video_render_scale() > 1u && completed_frames) {
        save_scaled_picture(out);
    }
}
