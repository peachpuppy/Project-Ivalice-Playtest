// A map that is cut by the upper edge of the picture (runtime/dev_top_edge.hpp): in the 16:9 picture every row of the
// map stands one row below the one before it, at each step of a camera that moves down. The DS picture keeps its break.
// Runs on the real video and 3D devices with an authored texture. IVALICE_DEV_RENDER_SCALE=2 checks the finer one too.
#include "dev_geometry.h"
#include "dev_top_edge.hpp"
#include "dev_video.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition)                                                                  \
    do {                                                                                  \
        if (!(condition)) {                                                               \
            std::printf("FAIL %s:%d %s (camera %d)\n", __FILE__, __LINE__, #condition, camera_y); \
            std::exit(1);                                                                 \
        }                                                                                 \
    } while (0)

extern "C" const uint8_t* dev_terrain_memory(uint32_t, unsigned) {
    return nullptr; // no map in the game's memory: no terrain preview
}

extern "C" void dev_fail(const char* reason) {
    std::printf("stop: %s\n", reason);
    std::exit(86);
}

namespace {

constexpr int ds_width = 256;
constexpr int wide_width = 342;
constexpr int margin = (wide_width - ds_width) / 2;
constexpr int picture_rows = 192;
constexpr unsigned lower_screen = 1;
constexpr uint32_t rgb = 0xffffff;
constexpr int piece_height = 32;
constexpr int map_height = 256;
constexpr int map_left = -40; // DS columns: the map reaches into both side strips
constexpr int map_right = 296;

int camera_y = 0;
uint64_t pictures = 0;

void write(uint32_t address, uint32_t value) {
    dev_geometry_write(address, value, 4);
}

void command(unsigned number, uint32_t value = 0) {
    write(0x04000400 + 4 * number, value);
}

// Neighbouring rows never have the same colour, and no two rows of the map do.
uint16_t row_colour(int row) {
    const unsigned red = 1 + row % 31;
    const unsigned green = 1 + row / 31;
    return static_cast<uint16_t>(0x8000 | (green << 5) | red);
}

void write_map_texture() {
    constexpr uint32_t bank_control = 0x04000240; // VRAMCNT_A: bank A for the CPU (0x80) or as texture memory (0x83)
    constexpr uint32_t bank_start = 0x06800000;
    constexpr int texture_width = 8;
    dev_video_write(0, bank_control, 0x80, 1);
    for (int row = 0; row < map_height; ++row) {
        for (int column = 0; column < texture_width; ++column) {
            const auto at = static_cast<uint32_t>(2 * (row * texture_width + column));
            dev_video_write(0, bank_start + at, row_colour(row), 2);
        }
    }
    dev_video_write(0, bank_control, 0x83, 1);
}

void start() {
    constexpr uint32_t power_control = 0x04000304; // POWCNT1 with bit 15 clear: the 3D picture is on the lower screen
    pictures = 0;
    dev_video_reset();
    dev_video_write(0, power_control, 0x020f, 2);
    for (unsigned matrix : {0u, 2u, 3u}) { // projection, position with direction, texture
        command(0x10, matrix);
        command(0x15);
    }
    write(0x04000350, 0);      // clear colour
    write(0x04000354, 0x7fff); // clear depth
    command(0x60, 0xbfff0000); // viewport: the whole screen
    write(0x04000060, 1);      // textures on
    write_map_texture();
    dev_video_write(0, 0x04000000, 0x10108, 4); // the 3D picture as the only layer
    dev_video_write(0, 0x05000000, 0, 2);
}

uint32_t clip_x(int ds_column) {
    return static_cast<uint32_t>(ds_column * 32 - 4096) & 0xffff;
}

// A row is 42 2/3 units high. The game's map projection rounds like this.
uint32_t clip_y(int row) {
    constexpr int row_scale = 174763; // 42 2/3 in 1/4096
    const int product = row * row_scale;
    const int from_top = product >= 0 ? (product + 4095) / 4096 : -(-product / 4096);
    return static_cast<uint32_t>(4096 - from_top) & 0xffff;
}

void corner(int ds_column, int row, int texture_column, int texture_row, uint32_t depth) {
    command(0x22, (static_cast<uint32_t>(texture_row * 16) << 16) | static_cast<uint32_t>(texture_column * 16));
    command(0x23, (clip_y(row) << 16) | clip_x(ds_column));
    command(0x23, depth);
}

constexpr uint32_t map_depth = 0x0ab4;  // as far back as a map of the game
constexpr uint32_t card_depth = 0xf023; // as near as a menu page

void draw_map(uint32_t depth = map_depth) {
    constexpr uint32_t direct_colour = (7u << 26) | (5u << 23); // 8 x 256 texels at address zero
    constexpr int texture_width = 8;
    command(0x29, 0x001f00c0);
    command(0x2a, direct_colour);
    command(0x20, 0x7fff);
    for (int row = 0; row < map_height; row += piece_height) {
        const int top = row - camera_y;
        if (top + piece_height <= 0 || top >= picture_rows) {
            continue;
        }
        command(0x40, 1);
        corner(map_left, top, 0, row, depth);
        corner(map_left, top + piece_height, 0, row + piece_height, depth);
        corner(map_right, top + piece_height, texture_width, row + piece_height, depth);
        corner(map_right, top, texture_width, row, depth);
        command(0x41);
    }
    command(0x50);
}

void finish_picture() {
    constexpr uint64_t ticks_per_line = 2130;
    constexpr uint64_t lines_per_picture = 263;
    constexpr uint64_t last_line = 262;
    dev_video_time(ticks_per_line * (pictures * lines_per_picture + last_line));
    ++pictures;
}

// How many rows of the picture do not show the map row that belongs there. `width` counts the picture's own pixels,
// `column` those of the DS size.
int wrong_rows(const uint32_t* picture, int width, int column, int scale, const std::vector<uint32_t>& map_colours) {
    int count = 0;
    for (int y = 0; y < picture_rows * scale; ++y) {
        const uint32_t shown = picture[y * width + column * scale] & rgb;
        count += shown != map_colours[static_cast<size_t>(y / scale + camera_y)];
    }
    return count;
}

// The DS picture's colour of each map row, read while no piece is cut by the upper edge.
std::vector<uint32_t> read_map_colours() {
    std::vector<uint32_t> colours(map_height);
    for (int part : {0, 64}) {
        camera_y = part;
        draw_map();
        finish_picture();
        finish_picture();
        const uint32_t* native = dev_video_presented_screen(lower_screen);
        CHECK(native);
        for (int y = 0; y < picture_rows; ++y) {
            colours[static_cast<size_t>(y + part)] = native[y * ds_width + ds_width / 2] & rgb;
        }
    }
    return colours;
}

void check_neighbours_differ(const std::vector<uint32_t>& map_colours) {
    for (int row = 1; row < map_height; ++row) {
        CHECK(map_colours[static_cast<size_t>(row)] != map_colours[static_cast<size_t>(row - 1)]);
    }
}

void check_step(const std::vector<uint32_t>& map_colours) {
    draw_map();
    finish_picture(); // its end starts drawing this list
    finish_picture();

    const int cut_rows = camera_y % piece_height ? piece_height - camera_y % piece_height : 0;
    const uint32_t* native = dev_video_presented_screen(lower_screen);
    CHECK(native && wrong_rows(native, ds_width, ds_width / 2, 1, map_colours) == cut_rows);

    unsigned width = 0;
    const uint32_t* wide = dev_video_window_wide(&width);
    CHECK(wide && width == wide_width);
    for (int column : {margin - 20, margin, wide_width / 2, wide_width - margin + 20}) {
        CHECK(wrong_rows(wide, wide_width, column, 1, map_colours) == 0);
    }

    unsigned fine_width = 0;
    unsigned fine_height = 0;
    const int scale = static_cast<int>(dev_video_render_scale());
    const uint32_t* fine = dev_video_presented_scaled(wide, width, &fine_width, &fine_height);
    CHECK((fine != nullptr) == (scale > 1));
    if (fine) {
        CHECK(fine_width == width * static_cast<unsigned>(scale));
        CHECK(wrong_rows(fine, wide_width * scale, wide_width / 2, scale, map_colours) == 0);
    }
    CHECK(wrong_rows(dev_video_presented_screen(lower_screen), ds_width, ds_width / 2, 1, map_colours) == cut_rows);
}

// The rows of a scene that fades in are in step from its first picture to its last. Otherwise they would jump when the
// fade is over.
void check_fade_in() {
    constexpr uint32_t blend_control = 0x04000050;
    constexpr uint32_t blend_fade = 0x04000054;
    constexpr uint32_t master_brightness = 0x0400006c;
    constexpr uint32_t darker_layer = 0xc1; // the 3D picture gets darker
    constexpr uint32_t darker_screen = 0x8000;
    for (bool is_whole_screen : {false, true}) {
        dev_video_write(0, blend_control, is_whole_screen ? 0 : darker_layer, 2);
        for (uint32_t step = 16; step-- > 0;) {
            dev_video_write(0, blend_fade, is_whole_screen ? 0 : step, 2);
            dev_video_write(0, master_brightness, is_whole_screen ? darker_screen | step : 0, 2);
            const std::vector<uint32_t> map_colours = read_map_colours();
            camera_y = piece_height / 2;
            draw_map();
            finish_picture();
            finish_picture();
            for (int column : {margin - 20, margin, wide_width / 2, wide_width - margin + 20}) {
                CHECK(wrong_rows(dev_video_window_wide(nullptr), wide_width, column, 1, map_colours) == 0);
            }
        }
    }
}

// A page of a menu is no map: the window shows it as the DS draws it.
void check_card() {
    camera_y = piece_height / 2;
    draw_map(card_depth);
    finish_picture();
    finish_picture();
    const uint32_t* native = dev_video_presented_screen(lower_screen);
    const uint32_t* wide = dev_video_window_wide(nullptr);
    CHECK(native && wide && wide != native);
    for (int y = 0; y < picture_rows; ++y) {
        const uint32_t* row = native + y * ds_width;
        CHECK(std::equal(row, row + ds_width, wide + y * wide_width + margin));
    }
}

// The rows are drawn with one width. A picture of another width must not take them.
void check_other_width() {
    camera_y = piece_height / 2;
    draw_map();
    finish_picture(); // its end starts drawing the first rows once more
    unsigned rows = 1;
    CHECK(!dev_geometry_top_rows_in_step(wide_width + 1, &rows) && rows == 0);
    CHECK(dev_geometry_top_rows_in_step(wide_width, &rows) && rows == piece_height / 2);
}

// The panels and texts of the 2D side stand in front of the map and stay as they are.
void check_covered_pixel() {
    constexpr uint32_t opaque = 0x1f000000;
    const uint32_t drawn[] = {opaque | 1, opaque | 1, opaque | 1, 0};
    const uint32_t in_step[] = {opaque | 2, opaque | 2, opaque | 1, opaque | 2};
    uint32_t picture[] = {1, 9, 1, 0};
    const auto shown = [](uint32_t pixel, unsigned, unsigned) { return pixel & rgb; };
    top_edge::write_rows(picture, drawn, in_step, 4, 1, shown);
    CHECK(picture[0] == 2 && picture[1] == 9 && picture[2] == 1 && picture[3] == 0);
}

void set_environment(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

} // namespace

int main() {
    set_environment("IVALICE_DEV_WIDE", "1");
    set_environment("IVALICE_DEV_WIDE_GATE", "0"); // 16:9 from the first picture on
    check_covered_pixel();
    start();
    const std::vector<uint32_t> map_colours = read_map_colours();
    check_neighbours_differ(map_colours);
    for (camera_y = 0; camera_y <= map_height - picture_rows; ++camera_y) {
        check_step(map_colours);
    }
    check_fade_in();
    check_card();
    check_other_width();
    dev_video_shutdown();
    std::printf("top edge: ok\n");
    return 0;
}
