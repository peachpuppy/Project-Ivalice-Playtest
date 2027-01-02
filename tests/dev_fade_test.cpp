// Fades of the 16:9 picture. Its side strips are our own drawing, its middle is the DS picture with the fade of the 2D
// engine. The test draws all 64 greys of the 3D picture across both, and at every step of every fade a row must have
// one colour from edge to edge. IVALICE_DEV_RENDER_SCALE=2 also checks that slanted edges stay fine during a fade.
#include "dev_geometry.h"
#include "dev_video.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#define CHECK(condition)                                                                                         \
    do {                                                                                                         \
        if (!(condition)) {                                                                                      \
            std::printf("FAIL %s:%d %s (blend %x, step %u, master %x)\n", __FILE__, __LINE__, #condition,        \
                        current.blend, current.step, current.master);                                            \
            std::exit(1);                                                                                        \
        }                                                                                                        \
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
constexpr int picture_rows = 192;
constexpr unsigned lower_screen = 1;
constexpr uint32_t rgb = 0xffffff;
constexpr int left_edge = -43; // DS columns of the 16:9 picture
constexpr int right_edge = 299;
constexpr uint32_t black = 0;
constexpr uint32_t white = 0x7fff;

struct Fade {
    uint32_t blend = 0;  // BLDCNT: 0x81 brightens the 3D picture, 0xc1 darkens it
    uint32_t step = 0;   // BLDY, 0 to 16
    uint32_t master = 0; // MASTER_BRIGHT, the whole screen: 0x4000 brightens, 0x8000 darkens, plus the step
};

Fade current;
uint64_t pictures = 0;

void write(uint32_t address, uint32_t value) {
    dev_geometry_write(address, value, 4);
}

void command(unsigned number, uint32_t value = 0) {
    write(0x04000400 + 4 * number, value);
}

void start() {
    constexpr uint32_t power_control = 0x04000304; // POWCNT1 with bit 15 clear: the 3D picture is on the lower screen
    dev_video_reset();
    dev_video_write(0, power_control, 0x020f, 2);
    for (unsigned matrix : {0u, 2u, 3u}) { // projection, position with direction, texture
        command(0x10, matrix);
        command(0x15);
    }
    write(0x04000350, 0);                       // clear colour
    write(0x04000354, 0x7fff);                  // clear depth
    command(0x60, 0xbfff0000);                  // viewport: the whole screen
    dev_video_write(0, 0x04000000, 0x10108, 4); // the 3D picture as the only layer
}

void set_fade(const Fade& fade) {
    current = fade;
    dev_video_write(0, 0x04000050, fade.blend, 2);
    dev_video_write(0, 0x04000054, fade.step, 2);
    dev_video_write(0, 0x0400006c, fade.master, 2);
}

void corner(int column, int row, uint32_t depth, uint32_t colour) {
    const auto x = static_cast<uint32_t>(column * 32 - 4096) & 0xffff;
    const auto y = static_cast<uint32_t>(4096 - row * 8192 / picture_rows) & 0xffff;
    command(0x20, colour);
    command(0x23, (y << 16) | x);
    command(0x23, depth);
}

void begin_polygon(unsigned kind) {
    command(0x29, 0x001f00c0); // solid, seen from both sides
    command(0x2a, 0);          // no texture
    command(0x40, kind);
}

void draw_background(uint32_t top, uint32_t bottom) {
    constexpr uint32_t depth = 0x0ab4; // as far back as a map of the game
    begin_polygon(1);
    corner(left_edge, 0, depth, top);
    corner(left_edge, picture_rows, depth, bottom);
    corner(right_edge, picture_rows, depth, bottom);
    corner(right_edge, 0, depth, top);
    command(0x41);
}

void draw_white_triangle() {
    constexpr uint32_t depth = 0x0100; // in front of the background
    begin_polygon(0);
    corner(20, 10, depth, white);
    corner(90, 180, depth, white);
    corner(230, 60, depth, white);
    command(0x41);
}

void finish_picture() {
    constexpr uint64_t ticks_per_line = 2130;
    constexpr uint64_t lines_per_picture = 263;
    constexpr uint64_t last_line = 262;
    dev_video_time(ticks_per_line * (pictures * lines_per_picture + last_line));
    ++pictures;
}

const uint32_t* show_picture() {
    command(0x50);
    finish_picture(); // its end starts drawing this list
    finish_picture();
    unsigned width = 0;
    const uint32_t* wide = dev_video_window_wide(&width);
    CHECK(wide && width == wide_width);
    return wide;
}

// How many greys the DS picture has. In the 16:9 picture every row has to be of one colour.
size_t check_rows() {
    draw_background(black, white);
    const uint32_t* wide = show_picture();
    const uint32_t* native = dev_video_presented_screen(lower_screen);
    CHECK(native);
    std::set<uint32_t> greys;
    for (int y = 0; y < picture_rows; ++y) {
        const uint32_t expected = native[y * ds_width + ds_width / 2] & rgb;
        greys.insert(expected);
        for (int x = 0; x < wide_width; ++x) {
            CHECK((wide[y * wide_width + x] & rgb) == expected);
        }
    }
    return greys.size();
}

// The pixels of the 16:9 picture in which the finer one shows more than one colour: the edges of the triangle.
int count_fine_pixels() {
    draw_background(black, black);
    draw_white_triangle();
    const uint32_t* wide = show_picture();
    const unsigned scale = dev_video_render_scale();
    unsigned width = 0;
    unsigned height = 0;
    const uint32_t* fine = dev_video_presented_scaled(wide, wide_width, &width, &height);
    CHECK(fine && width == wide_width * scale && height == picture_rows * scale);
    int count = 0;
    for (unsigned y = 0; y < picture_rows; ++y) {
        for (unsigned x = 0; x < wide_width; ++x) {
            const uint32_t* first = fine + y * scale * width + x * scale;
            bool is_fine = false;
            for (unsigned i = 0; i < scale * scale; ++i) {
                is_fine |= ((first[i / scale * width + i % scale] ^ *first) & rgb) != 0;
            }
            count += is_fine;
        }
    }
    return count;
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
    start();
    set_fade({});
    CHECK(check_rows() == 64);
    for (uint32_t step = 1; step <= 16; ++step) {
        for (const Fade& fade : {Fade{0x81, step, 0}, Fade{0xc1, step, 0}, Fade{0, 0, 0x4000 | step},
                                 Fade{0, 0, 0x8000 | step}, Fade{0xc1, step, 0x4005}}) {
            set_fade(fade);
            check_rows();
        }
    }
    if (dev_video_render_scale() > 1) {
        set_fade({});
        const int fine_pixels = count_fine_pixels();
        CHECK(fine_pixels > 100);
        for (const Fade& fade : {Fade{0x81, 5, 0}, Fade{0xc1, 5, 0}, Fade{0, 0, 0x4005}, Fade{0, 0, 0x8005}}) {
            set_fade(fade);
            CHECK(count_fine_pixels() == fine_pixels);
        }
    }
    dev_video_shutdown();
    std::printf("fades: ok\n");
    return 0;
}
