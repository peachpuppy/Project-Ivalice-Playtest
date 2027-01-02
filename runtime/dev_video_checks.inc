// For developers: checks of our own drawing against the game's picture, counters, and copies of the video memory.
// Nothing here runs without its switch. Part of dev_video.cpp.

static unsigned long long checked_light_frames;
static unsigned long long checked_light_rows;
static unsigned long long light_pixels_different;

// For developers (IVALICE_DEV_EFFECT_TRACE=1): in the middle our own drawing of the light must give the game's own
// pixels.
static void verify_effect_light() {
    const unsigned slot = finished_slot();
    const unsigned margin = side_width();
    const auto& rows_3d = wide_rows[slot];
    const uint32_t* native = ds_picture(lower_screen);
    unsigned different = 0;
    unsigned rows = 0;
    for (unsigned y = 0; y < ds_rows; ++y) {
        const auto& light = light_rows[slot][y];
        if (!light.valid) {
            continue;
        }
        ++rows;
        for (unsigned x = 0; x < ds_columns; ++x) {
            const unsigned column = x + margin;
            const uint32_t predicted = rgb_from_3d(light.combine(rows_3d[y * wide_width + column], column));
            different += predicted != (native[y * ds_columns + x] & rgb_mask);
        }
    }
    ++checked_light_frames;
    checked_light_rows += rows;
    light_pixels_different += different;
    if (different || rows < ds_rows) {
        std::fprintf(stderr, "DEV_EFFECT_VERIFY frame=%llu valid_rows=%u differing_pixels=%u\n",
                     printable(completed_frames), rows, different);
    }
}

static void report_effect_light() {
    if (effect_trace) {
        std::fprintf(stderr, "DEV_EFFECT_VERIFY_TOTAL frames=%llu rows=%llu differing_pixels=%llu\n",
                     checked_light_frames, checked_light_rows, light_pixels_different);
    }
}

// From which column to which the light was drawn, for three rows of each picture.
static void report_light_row(const dev_wide_effect::LightRow& light, unsigned y) {
    constexpr uint16_t is_opaque = 0x8000;
    if ((y != 20u && y != 96u && y != 170u) || !light.valid) {
        return;
    }
    int first = -1;
    int last = -1;
    for (unsigned column = 0; column < wide_width; ++column) {
        if (light.color[column] & is_opaque) {
            first = first < 0 ? static_cast<int>(column) : first;
            last = static_cast<int>(column);
        }
    }
    std::fprintf(stderr, "DEV_EFFECT_ROW frame=%llu y=%u ref=%d,%d pa=%d pc=%d bg=%04x alpha=%04x drawn=%d..%d\n",
                 printable(completed_frames + 1u), y, light.ref_x, light.ref_y, light.pa, light.pc, light.bg,
                 light.alpha, first, last);
}

static void reset_effect_light() {
    has_effect_light[0] = has_effect_light[1] = false;
    spell_light = {};
    track_effect = read_setting("IVALICE_DEV_WIDE_EFFECTS") == "1";
    effect_trace = track_effect && read_setting("IVALICE_DEV_EFFECT_TRACE") == "1";
    checked_light_frames = checked_light_rows = light_pixels_different = 0;
}

// Which pages the audit has looked at. Without it "nothing found" could also mean "never seen".
static struct {
    int view = -1;
    uint64_t first = 0;
    uint64_t last = 0;
    uint64_t checked = 0;
    uint64_t skipped = 0;
} audit_view;

static void report_audited_view() {
    if (audit_view.view >= 0) {
        std::fprintf(stderr, "DEV_WIDE_2D_VIEW view=%d frames=%llu..%llu checked=%llu skipped=%llu\n", audit_view.view,
                     printable(audit_view.first), printable(audit_view.last), printable(audit_view.checked),
                     printable(audit_view.skipped));
    }
}

static void audit_2d_picture() {
    const unsigned slot = finished_slot();
    if (presented_mode[slot] != audit_view.view) {
        report_audited_view();
        audit_view = {presented_mode[slot], completed_frames, completed_frames, 0, 0};
    }
    audit_view.last = completed_frames;
    // The Dispatch board stands on a card of ours, which does not wait for the 16:9 decision.
    if ((wide_gate != 1 && presented_mode[slot] != dispatch_mode) || ds_3d_rows[slot].size() != ds_columns * ds_rows ||
        is_display_off(slot)) {
        ++audit_view.skipped;
        return;
    }
    ++audit_view.checked;
    const uint32_t* native = ds_picture(lower_screen);
    full_over::Unexplained unexplained;
    for (unsigned y = 0; y < ds_rows; ++y) {
        full_over::unexplained_row(
            native + size_t(y) * ds_columns, ds_3d_rows[slot].data() + size_t(y) * ds_columns, unexplained,
            [&](uint32_t pixel, unsigned x) { return present_3d(pixel, x + side_width(), y, slot); });
    }
    if (unexplained.all) {
        std::fprintf(
            stderr,
            "DEV_WIDE_2D frame=%llu view=%d px=%u left=%u right=%u dispcnt=%08x bld=%08x bldy=%04x master=%04x\n",
            printable(completed_frames), presented_mode[slot], unexplained.all, unexplained.left, unexplained.right,
            frame_registers[slot][kept_display], frame_registers[slot][kept_blend], frame_registers[slot][kept_fade],
            master_brightness[slot]);
    }
}

// Added to the 2D renderer by tools/prepare_dev_video_source.py.
void nds_gpu2d_dev_late_stats(uint64_t* frames, uint64_t* fallbacks, uint64_t* rows);

// For developers (IVALICE_DEV_2D_STATS=1): what the 2D threads did, told when the program ends.
static void report_2d_workers() {
    if (read_setting("IVALICE_DEV_2D_STATS") != "1") {
        return;
    }
    NdsGpu2dProfile profile{};
    nds_gpu2d_profile(&profile);
    uint64_t late_frames = 0;
    uint64_t late_fallbacks = 0;
    uint64_t late_rows = 0;
    nds_gpu2d_dev_late_stats(&late_frames, &late_fallbacks, &late_rows);
    unsigned long long row_waits = 0;
    unsigned long long row_wait_ns = 0;
    dev_geometry_rows_wait(&row_waits, &row_wait_ns);
    std::fprintf(stderr,
                 "DEV_2D_STATS workers=%u threaded=%llu inline=%llu helped=%llu fence_wait_ms=%.1f render_ms=%.1f "
                 "scanlines=%llu captures=%llu late_frames=%llu late_fallbacks=%llu late_fence_rows=%llu "
                 "row_waits=%llu row_wait_ms=%.1f drains",
                 requested_2d_workers(), static_cast<unsigned long long>(profile.threaded_lines),
                 static_cast<unsigned long long>(profile.inline_lines),
                 static_cast<unsigned long long>(profile.fence_helped_lines),
                 static_cast<double>(profile.fence_wait_ns) / 1e6, static_cast<double>(profile.render_ns) / 1e6,
                 static_cast<unsigned long long>(profile.scanlines),
                 static_cast<unsigned long long>(profile.staged_captures), static_cast<unsigned long long>(late_frames),
                 static_cast<unsigned long long>(late_fallbacks), static_cast<unsigned long long>(late_rows), row_waits,
                 static_cast<double>(row_wait_ns) / 1e6);
    for (uint32_t cause = 0; cause < NDS_GPU2D_FENCE_CAUSE_COUNT; ++cause) {
        std::fprintf(stderr, " %s=%llu/%llu", nds_gpu2d_fence_cause_name(cause),
                     static_cast<unsigned long long>(profile.fence_drains[cause]),
                     static_cast<unsigned long long>(profile.fenced_lines[cause]));
    }
    std::fprintf(stderr, "\n");
}

enum class MemoryPart { layers, sprites, palette, sprite_table };

// One part of the video memory as the 2D renderer reads it, in whichever banks it lies.
static std::vector<uint8_t> read_memory_part(int engine, MemoryPart part, uint32_t size) {
    std::vector<uint8_t> contents(size, 0);
    if (part == MemoryPart::layers) {
        for (uint32_t offset = 0; offset < size; ++offset) {
            contents[offset] = static_cast<uint8_t>(nds_vram_read_bg(engine, offset, 1));
        }
        return contents;
    }
    if (part == MemoryPart::sprites) {
        for (uint32_t offset = 0; offset < size; ++offset) {
            contents[offset] = static_cast<uint8_t>(nds_vram_read_obj(engine, offset, 1));
        }
        return contents;
    }
    const uint8_t* source =
        part == MemoryPart::palette ? nds_vram_renderer_palette(engine) : nds_vram_renderer_oam(engine);
    if (source) {
        std::memcpy(contents.data(), source, size);
    }
    return contents;
}

static void write_memory_part(const char* path, const std::vector<uint8_t>& contents) {
    FILE* file = nullptr;
#ifdef _WIN32
    if (fopen_s(&file, path, "wb")) {
        file = nullptr;
    }
#else
    file = std::fopen(path, "wb");
#endif
    if (file) {
        std::fwrite(contents.data(), 1, contents.size(), file);
        std::fclose(file);
    }
}

void dev_video_dump_vram(const char* directory, unsigned long long frame) {
    if (!directory) {
        return;
    }

    struct Part {
        const char* name;
        MemoryPart part;
        uint32_t size[2]; // in the main and in the sub engine
    };

    constexpr Part parts[] = {{"bg", MemoryPart::layers, {0x80000, 0x20000}},
                              {"obj", MemoryPart::sprites, {0x40000, 0x20000}},
                              {"pal", MemoryPart::palette, {0x400, 0x400}},
                              {"oam", MemoryPart::sprite_table, {0x400, 0x400}}};
    for (int engine = 0; engine < 2; ++engine) {
        for (const Part& part : parts) {
            char path[1024];
            std::snprintf(path, sizeof(path), "%s/vram-%llu-%d-%s.bin", directory, frame, engine, part.name);
            write_memory_part(path, read_memory_part(engine, part.part, part.size[engine]));
        }
    }
    std::fprintf(stderr, "DEV_VRAM_DUMP frame=%llu dir=%s\n", frame, directory);
}
