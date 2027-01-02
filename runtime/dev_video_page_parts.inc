// What the pages of the window ask about the finished picture: which page it was drawn for, how bright it is, and
// pieces of it that the pages show somewhere else. Part of dev_video.cpp.

// Only for the window's cards. A full picture has none.
int dev_video_presented_ui_mode(void) {
    if (!completed_frames) {
        return 0;
    }
    const unsigned slot = finished_slot();
    const int mode = presented_mode[slot];
    return mode == dev_full_picture_mode ? 0 : scene_room::pack(mode, panel_room[slot]);
}

int dev_video_shifted_dial(void) {
    return completed_frames ? shifted_dial[finished_slot()] : 0;
}

int dev_video_area_panel_top(void) {
    const unsigned slot = finished_slot();
    return completed_frames && !is_display_off(slot) ? area_panel_top[slot] : -1;
}

int dev_video_dispatch_board(uint32_t* pixels) {
    if (!pixels || !completed_frames || wide_width <= ds_columns) {
        return 0;
    }
    if (dispatch_resume::board.draw(pixels, completed_frames)) {
        return 1;
    }
    if (completed_frames == restored_frame || dev_video_presented_ui_mode() != dispatch_mode) {
        return 0; // the rows below still belong to the scene before the load
    }
    const auto& layer = wide_rows[finished_slot()];
    if (layer.size() != size_t(wide_width) * ds_rows) {
        return 0;
    }
    const auto offset = side_width();
    for (unsigned y = 0; y < ds_rows; ++y) {
        const auto* row = layer.data() + size_t(y) * wide_width + offset;
        for (unsigned x = 0; x < ds_columns; ++x) {
            pixels[ds_columns * y + x] = (row[x] >> 24) ? rgb_from_3d(row[x]) : 0;
        }
    }
    return 1;
}

int dev_video_page_under_help(uint32_t* pixels) {
    if (!pixels || !completed_frames) {
        return 0;
    }
    const auto& saved = job_resume::transition.background;
    const auto& rows = saved.ready(completed_frames, wide_width) && !saved.under_help.empty()
                           ? saved.under_help
                           : page_under_help_rows[finished_slot()];
    if (rows.size() != ds_columns * ds_rows) {
        return 0;
    }
    std::transform(rows.begin(), rows.end(), pixels,
                   [](uint32_t pixel) { return pixel >> 24 ? rgb_from_3d(pixel) : 0u; });
    return 1;
}

int dev_video_upper_picture(uint16_t* texels) {
    const unsigned engine = (power & main_engine_above) ? 0u : 1u;
    const uint32_t base = engine ? sub_engine : main_engine;
    const uint8_t* palette_bytes = nds_vram_renderer_palette(static_cast<int>(engine));
    if (!texels || !palette_bytes) {
        return 0;
    }
    std::array<uint16_t, 256> palette;
    std::memcpy(palette.data(), palette_bytes, sizeof palette);
    std::array<uint16_t, 4> control;
    for (unsigned layer = 0; layer < 4u; ++layer) {
        control[layer] = static_cast<uint16_t>(nds_gpu2d_read(base + layer_control + 2u * layer, 2));
    }
    const uint32_t display = nds_gpu2d_read(base, 4);
    if (title_wide::decode_upper(
            display, control,
            [&](uint32_t address) {
                return static_cast<unsigned>(nds_vram_read_bg(static_cast<int>(engine), address, 1)) & 255u;
            },
            palette.data(), texels)) {
        return 1;
    }
    static bool is_reported = false;
    if (!is_reported) {
        is_reported = true;
        std::fprintf(stderr, "DEV_TITLE_WIDE upper screen %c display=%08x bg=%04x,%04x,%04x,%04x\n", engine ? 'B' : 'A',
                     display, control[0], control[1], control[2], control[3]);
    }
    return 0;
}

// For developers (IVALICE_DEV_ROSTER_FLOOR_CHECK=1): the floor is also drawn inside the frame. This counts how much of
// that is the same as in the frame, in the first eight rows and in the last 32 columns.
static void report_roster_floor(const roster_floor::Beyond& floor, const roster_floor::Pieces& pieces, unsigned slot) {
    constexpr unsigned checked_rows = 8;
    constexpr unsigned checked_columns = 32;
    unsigned same_at_top = 0;
    unsigned same_at_right = 0;
    const auto& frame = wide_rows[slot];
    const bool can_compare = floor.ok && frame.size() == static_cast<size_t>(wide_width) * ds_rows;
    for (unsigned y = 0; can_compare && y < ds_rows; ++y) {
        const uint32_t* in_frame = frame.data() + static_cast<size_t>(y) * wide_width;
        const uint32_t* ours =
            floor.pixel.data() + (y + roster_floor::above) * static_cast<size_t>(roster_floor::width);
        for (unsigned x = 0; x < wide_width; ++x) {
            const bool is_same = faded_3d(in_frame[x], slot) == ours[x];
            same_at_top += y < checked_rows && is_same;
            same_at_right += x >= wide_width - checked_columns && is_same;
        }
    }
    std::fprintf(stderr,
                 "DEV_ROSTER_FLOOR frame=%llu ok=%d mode=%d top=%u/%u right=%u/%u light=%d:%d:%d pattern=%d other=%d\n",
                 printable(completed_frames), floor.ok ? 1 : 0, presented_mode[slot], same_at_top,
                 wide_width * checked_rows, same_at_right, checked_columns * ds_rows, pieces.bands, pieces.band[0].y1,
                 pieces.band[1].y1, pieces.tiles, pieces.strange);
}

static void draw_roster_floor(roster_floor::Beyond& floor, roster_floor::Pieces& pieces, unsigned slot) {
    const bool is_checked = is_roster_floor_checked();
    roster_floor::draw(floor, pieces, is_checked);
    if (floor.ok) {
        for (int y = 0; y < roster_floor::above + roster_floor::rows; ++y) {
            const int first = is_checked || y < roster_floor::above ? 0 : floor.frame;
            for (int x = first; x < roster_floor::width; ++x) {
                uint32_t& pixel = floor.pixel[static_cast<size_t>(y) * roster_floor::width + static_cast<size_t>(x)];
                pixel = faded_3d(pixel, slot);
            }
        }
    } else {
        static bool is_reported = false;
        if (!is_reported) {
            is_reported = true;
            std::fprintf(stderr, "DEV_ROSTER_FLOOR unknown frame=%llu light=%d pattern=%d other=%d: not continued\n",
                         printable(completed_frames), pieces.bands, pieces.tiles, pieces.strange);
        }
    }
    if (is_checked) {
        report_roster_floor(floor, pieces, slot);
    }
}

// The roster's floor beyond the 16:9 frame (dev_roster_floor.hpp), in the colours the side strips get. The light of an
// effect does not matter here: on the roster it is a narrow beam over the unit that changes its job, far from the
// edges, and the game leaves that layer switched on, empty, until the menu closes.
const uint32_t* dev_video_roster_floor(unsigned* frame_width) {
    const auto& saved = job_resume::transition.background;
    if (saved.ready(completed_frames, wide_width)) {
        return with_width(saved.scene.data(), wide_width, frame_width);
    }
    static roster_floor::Beyond floor;
    static uint64_t drawn_frame = UINT64_MAX;
    if (!completed_frames || wide_width <= ds_columns) {
        return nullptr;
    }
    const unsigned slot = finished_slot();
    roster_floor::Pieces& pieces = roster_floor_pieces[slot];
    if (!pieces.any() || is_display_off(slot)) {
        return nullptr;
    }
    if (drawn_frame != completed_frames) {
        drawn_frame = completed_frames;
        draw_roster_floor(floor, pieces, slot);
    }
    if (!floor.ok) {
        return nullptr;
    }
    return with_width(floor.pixel.data(), static_cast<unsigned>(floor.frame), frame_width);
}

// The scale of dev_video_light: 0 is black, 16 the game's own colours, 32 white. `black` and `white` are what the fades
// make of these two colours, 0 to 255.
static int light_level(int black, int white) {
    return black ? 16 + (black * 16 + 127) / 255 : (white * 16 + 127) / 255;
}

constexpr uint32_t black_of_3d = 0;
constexpr uint32_t white_of_3d = 0x3f3f3f; // six bits a colour

int dev_video_light(void) {
    if (!completed_frames) {
        return 16;
    }
    const unsigned slot = finished_slot();
    if (is_display_off(slot)) {
        return 32; // a screen that is off is white
    }
    const auto faded = [slot](uint32_t colour) { return static_cast<int>(faded_3d(colour, slot) & 255u); };
    return light_level(faded(black_of_3d), faded(white_of_3d));
}

static int read_upper_light() {
    const bool is_main_above = (power & main_engine_above) != 0;
    const uint32_t base = is_main_above ? main_engine : sub_engine;
    const uint32_t display = nds_gpu2d_read(base, 4);
    const uint32_t blend = nds_gpu2d_read(base + blend_control, 4);
    if (wide_gate_rule::display_off(display)) {
        return 32;
    }
    const auto master = static_cast<uint16_t>(nds_gpu2d_read(base + video_registers::master_bright, 2));
    const uint32_t layers = (display >> 8) & 31u;
    const bool fades_all_layers = layers && (blend & layers) == layers;
    const uint32_t fade = is_main_above ? main_fade : sub_fade;
    // shown_rgb looks whether layer 0 fades. Here that stands for all of them.
    const uint32_t blend_of_all = fades_all_layers ? blend | 1u : blend & ~1u;
    const auto faded = [&](uint32_t colour) {
        return static_cast<int>(full_over::shown_rgb(colour, blend_of_all, fade, master) & 255u);
    };
    return light_level(faded(black_of_3d), faded(white_of_3d));
}

int dev_video_upper_light(void) {
    return completed_frames ? upper_light[finished_slot()] : 16;
}
