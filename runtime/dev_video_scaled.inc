// The lower screen with a 3D picture that is two to four times as sharp (dev_render_scale.hpp). Part of dev_video.cpp.

static std::vector<uint32_t> scaled_picture;
static unsigned long long scaled_frames;
static unsigned long long scaled_refused_frames;
static unsigned long long scaled_pixels_sharp;
static unsigned long long scaled_pixels_all;
static uint64_t fine_pictures;
static uint64_t fine_raster_ns;
static uint64_t fine_compose_ns;

// For captures: white where a pixel came from the sharper picture, and why the others did not.
static std::vector<uint32_t> scaled_mask;
static unsigned pixels_without_3d;
static unsigned pixels_not_equal;
static unsigned mismatch_reports;

static uint64_t clock_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct SharpPicture {
    const uint32_t* pixels = nullptr;
    unsigned width = 0;
    unsigned height = 0;
    const uint32_t* rows = nullptr; // the DS-sized 3D rows that belong to it, if the 3D engine has other ones already
};

// The 3D engine draws the game's own list again. The 16:9 rows of a full picture or of a bare scene come from another
// list, so there is no sharper version of them.
static SharpPicture draw_sharp_picture(unsigned scale, unsigned native_width, bool is_for_window) {
    SharpPicture sharp;
    const int mode = presented_mode[finished_slot()];
    const bool has_other_list = mode == dev_full_picture_mode || mode == dev_bare_scene_mode;
    if (dev_geometry_enabled() && native_width <= dev_geometry_width() && !has_other_list) {
        if (is_for_window) {
            sharp.pixels = dev_geometry_finished_fine_picture(scale, &sharp.rows);
            sharp.width = dev_geometry_width() * scale;
            sharp.height = ds_rows * scale;
        } else {
            unsigned refused = 0;
            sharp.pixels = dev_geometry_scaled_frame(scale, &sharp.width, &sharp.height, &refused);
        }
    }
    if (!sharp.pixels) {
        ++scaled_refused_frames;
    }
    return sharp;
}

// For captures: marks one pixel in the mask, and reports a few that show the 3D picture in another colour than
// expected.
static void mark_scaled_pixel(uint32_t& mask, bool is_3d_only, const uint32_t* row_3d, unsigned x, unsigned y,
                              unsigned column, uint32_t colour) {
    constexpr uint32_t from_sharp = 0xffffff;
    constexpr uint32_t covered = 0x800000;
    constexpr uint32_t without_3d = 0x000080;
    constexpr unsigned max_reports = 6;
    const bool has_geometry = row_3d && (row_3d[column] >> 24);
    mask = is_3d_only ? from_sharp : has_geometry ? covered : without_3d;
    if (row_3d && !has_geometry) {
        ++pixels_without_3d;
    }
    if (!has_geometry || is_3d_only) {
        return;
    }
    ++pixels_not_equal;
    if (mismatch_reports < max_reports && !(x % 37) && !(y % 23)) {
        ++mismatch_reports;
        std::fprintf(stderr, "DEV_RENDER_SCALE_MISMATCH x=%u y=%u presented=%06x expected=%06x raw3d=%08x\n", x, y,
                     colour, present_3d(row_3d[column], column, y, finished_slot()), row_3d[column]);
    }
}

// `shown(pixel, column, y)` is the colour of a pixel of the 3D picture on the screen.
template<class Shown>
static void compose_scaled(const uint32_t* presented, unsigned native_width, unsigned scale, const SharpPicture& sharp,
                           bool capture_diagnostics, Shown shown) {
    const uint32_t* sharp_pixels = sharp.pixels;
    const unsigned sharp_width = sharp.width;
    // The sharper picture is always as wide as the 3D engine draws. A 4:3 picture lies in its middle.
    const unsigned margin = sharp_pixels ? (dev_geometry_width() - native_width) / 2u : 0u;
    const unsigned scaled_width = native_width * scale;
    for (unsigned y = 0; y < ds_rows; ++y) {
        const uint32_t* row_3d = nullptr;
        if (sharp.rows) {
            row_3d = sharp.rows + static_cast<size_t>(y) * dev_geometry_width();
        } else if (sharp_pixels) {
            row_3d = dev_geometry_wide_line(static_cast<int>(y));
        }
        for (unsigned x = 0; x < native_width; ++x) {
            // The 2D engine also uses the top byte. Only the colour is compared.
            const uint32_t colour = presented[static_cast<size_t>(y) * native_width + x] & rgb_mask;
            const unsigned column = x + margin;
            const bool is_3d_only =
                row_3d && (row_3d[column] >> 24) && shown(row_3d[column], column, y) == colour;
            scaled_pixels_sharp += is_3d_only;
            ++scaled_pixels_all;
            if (capture_diagnostics) {
                uint32_t& mask = scaled_mask[static_cast<size_t>(y) * native_width + x];
                mark_scaled_pixel(mask, is_3d_only, row_3d, x, y, column, colour);
            }
            auto* destination = scaled_picture.data() + static_cast<size_t>(y) * scale * scaled_width + x * scale;
            const auto* source =
                is_3d_only ? sharp_pixels + static_cast<size_t>(y) * scale * sharp_width + column * scale : nullptr;
            scaled_composite::write_block(destination, scaled_width, scale, colour, source, sharp_width,
                                          [&](uint32_t pixel) { return shown(pixel, column, y); });
        }
    }
}

// The sharper picture. Where the presented pixel has exactly the colour of the 3D picture, nothing covers it, and the
// small pixels of the sharper 3D picture take its place. All others (text, panels, blended layers) are only enlarged.
// Captures call it before the 3D engine starts the next picture, the window afterwards.
static const uint32_t* present_scaled(const uint32_t* presented, unsigned native_width, unsigned* width,
                                      unsigned* height, bool capture_diagnostics, bool is_for_window = false) {
    const unsigned scale = dev_video_render_scale();
    if (scale < 2u || !completed_frames || scene_shown || completed_frames == restored_frame) {
        return nullptr;
    }
    if (!presented || native_width < ds_columns || native_width > widest_picture) {
        return nullptr;
    }
    static const bool is_measured = [] {
        const char* text = std::getenv("IVALICE_DEV_FINE_TIMING");
        return text && !std::strcmp(text, "1");
    }();
    const bool is_timed = is_measured && !capture_diagnostics;
    const uint64_t raster_start = is_timed ? clock_ns() : 0;
    const SharpPicture sharp = draw_sharp_picture(scale, native_width, is_for_window);
    const uint64_t compose_start = is_timed ? clock_ns() : 0;
    // The window can draw the picture as it is. A capture still wants the enlarged one.
    if (!sharp.pixels && !capture_diagnostics) {
        return nullptr;
    }
    scaled_picture.resize(static_cast<size_t>(native_width * scale) * ds_rows * scale);
    if (capture_diagnostics) {
        scaled_mask.resize(static_cast<size_t>(native_width) * ds_rows);
        pixels_without_3d = pixels_not_equal = mismatch_reports = 0;
    }
    const unsigned slot = finished_slot();
    if (has_effect_light[slot]) {
        compose_scaled(presented, native_width, scale, sharp, capture_diagnostics,
                       [slot](uint32_t pixel, unsigned x, unsigned y) { return present_3d(pixel, x, y, slot); });
    } else {
        const full_over::ShownColours colours(frame_registers[slot][kept_blend], frame_registers[slot][kept_fade],
                                              master_brightness[slot]);
        compose_scaled(presented, native_width, scale, sharp, capture_diagnostics,
                       [&colours](uint32_t pixel, unsigned, unsigned) { return colours(pixel); });
    }
    ++scaled_frames;
    if (is_timed) {
        ++fine_pictures;
        fine_raster_ns += compose_start - raster_start;
        fine_compose_ns += clock_ns() - compose_start;
    }
    if (height) {
        *height = ds_rows * scale;
    }
    return with_width(scaled_picture.data(), native_width * scale, width);
}

const uint32_t* dev_video_presented_scaled(const uint32_t* native, unsigned native_width, unsigned* width,
                                           unsigned* height) {
    return present_scaled(native, native_width, width, height, false);
}

const uint32_t* dev_video_window_scaled(const uint32_t* native, unsigned native_width, unsigned* width,
                                        unsigned* height) {
    return present_scaled(native, native_width, width, height, false, true);
}

static void report_scaled_pictures() {
    if (fine_pictures) {
        std::fprintf(stderr, "DEV_FINE_TIMING live=%llu raster_ms_per_frame=%.3f compose_ms_per_frame=%.3f\n",
                     printable(fine_pictures), static_cast<double>(fine_raster_ns) / (1e6 * fine_pictures),
                     static_cast<double>(fine_compose_ns) / (1e6 * fine_pictures));
    }
    if (dev_video_render_scale() > 1u || is_render_scale_checked()) {
        dev_geometry_scaled_report();
        std::fprintf(stderr, "DEV_RENDER_SCALE_PRESENT scale=%u frames=%llu refused=%llu pixels_3d=%llu pixels=%llu\n",
                     dev_video_render_scale(), scaled_frames, scaled_refused_frames, scaled_pixels_sharp,
                     scaled_pixels_all);
    }
}
