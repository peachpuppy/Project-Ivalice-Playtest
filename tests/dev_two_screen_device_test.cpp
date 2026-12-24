// A summon over both DS screens on the real 2D and 3D devices, with authored rectangles only. The DS's own two screens
// must be the same with and without the 16:9 scene, also around the changes of width; the scene must be there in its
// pictures and gone in the first picture that has other registers.
#include "dev_geometry.h"
#include "dev_snapshot.h"
#include "dev_two_screen_scene.hpp"
#include "dev_video.h"
#include "gpu2d.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: %s (picture %d)\n", __FILE__, __LINE__, #condition, picture); \
            std::exit(1); \
        } \
    } while (0)

extern "C" const uint8_t* dev_terrain_memory(uint32_t, unsigned) {
    return nullptr; // no map: no terrain preview
}
extern "C" void dev_fail(const char* reason) {
    std::fprintf(stderr, "stop: %s\n", reason);
    std::exit(86);
}

namespace {

int picture;
constexpr uint32_t ticks_per_line = 2130, lines_per_picture = 263;
constexpr int first_scene_picture = 3, last_scene_picture = 12, pictures = 18;
constexpr int picture_without_new_list = 8;
constexpr int first_mixed_picture = 7; // the game starts with whole new pictures
constexpr int late_picture = 9; // the game writes nothing at all: the same half again, and no capture

void write_3d(uint32_t address, uint32_t value) {
    dev_geometry_write(address, value, 4);
}
void command(unsigned number, uint32_t value = 0) {
    write_3d(0x04000400 + 4 * number, value);
}

// The other engine shows the kept lower half as a bitmap background and the kept upper half as twelve bitmap sprites.
void prepare_kept_halves() {
    constexpr uint32_t engine_b_background_2 = 0x0400100c, engine_b_scale_x = 0x04001020, engine_b_scale_y = 0x04001026;
    constexpr uint32_t engine_b_sprites = 0x07000400;
    constexpr int sprite_size = 64, tile_size = 8, tiles_per_row = 32;
    dev_video_write(0, engine_b_background_2, 0x4084, 2); // direct colours, 256 x 256
    dev_video_write(0, engine_b_scale_x, 0x0100, 2);
    dev_video_write(0, engine_b_scale_y, 0x0100, 2);
    for (int i = 0; i < 128; ++i) {
        const bool is_used = i < 12;
        const int x = i % 4 * sprite_size, y = is_used ? i / 4 * sprite_size : 0;
        const uint32_t place = engine_b_sprites + 8u * static_cast<uint32_t>(i);
        const int first_tile = x / tile_size + y / tile_size * tiles_per_row;
        dev_video_write(0, place, static_cast<uint32_t>(y) | (is_used ? 0x0c00 : 0x0200), 2); // a bitmap, or hidden
        dev_video_write(0, place + 2, static_cast<uint32_t>(x) | 0xc000, 2);                  // 64 x 64
        dev_video_write(0, place + 4, static_cast<uint32_t>(first_tile) | 0xf000, 2);
    }
}

void start() {
    picture = 0;
    dev_video_reset();
    dev_video_write(0, 0x04000304, 0x820f, 2);
    command(0x10, 0);
    command(0x15);
    command(0x10, 2);
    command(0x15);
    command(0x10, 3);
    command(0x15);
    write_3d(0x04000350, 0x001f0000); // opaque black behind everything
    write_3d(0x04000354, 0x7fff);
    command(0x60, 0xbfff0000);
    prepare_kept_halves();
}

// A rectangle of one colour; x from -214 to 470 is the 16:9 scene, 0 to 256 the DS.
void rectangle(int x0, int y0, int x1, int y1, uint32_t colour) {
    const auto across = [](int x) { return static_cast<uint32_t>(x * 4096 / 128 - 4096) & 0xffffu; };
    const auto down = [](int y) { return static_cast<uint32_t>(4096 - y * 4096 / 96) & 0xffffu; };
    command(0x29, 0x001f00c0);
    command(0x2a, 0);
    command(0x20, colour);
    command(0x40, 1);
    const int corners[4][2] = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}};
    for (const auto& corner : corners) {
        command(0x23, (down(corner[1]) << 16) | across(corner[0]));
        command(0x23, 0);
    }
    command(0x41);
}

void draw_list() {
    rectangle(-214, 0, 470, 192, picture % 2 ? 0x1111 : 0x2222); // over the whole width
    rectangle(20 + 5 * picture, 40, 90 + 5 * picture, 150, 0x03ff);
    command(0x50);
}

bool is_scene_picture() {
    return picture >= first_scene_picture && picture <= last_scene_picture;
}

// The halves come in turn. After the late picture they go on with the one that is due.
bool draws_upper_half() {
    const int turn = picture > late_picture ? picture - 1 : picture;
    return is_scene_picture() && turn % 2 == 0;
}

void write_registers() {
    const bool is_upper = draws_upper_half();
    dev_video_write(0, 0x04000304, is_upper ? 0x820f : 0x020f, 2);
    const uint32_t kept_bank = is_upper ? 3 : 2; // the mix reads what the bank had before
    const uint32_t mode = is_scene_picture() && picture >= first_mixed_picture ? 0x00020108 : 0x00010108; // memory : 3D
    dev_video_write(0, 0x04000000, is_scene_picture() ? mode | kept_bank << 18 : mode, 4);
    dev_video_write(0, 0x04001000, is_scene_picture() ? (is_upper ? 0x00010435 : 0x00011035) : 0x00010000, 4);
    constexpr uint32_t for_capture = 0x80, for_engine_b = 0x84;
    dev_video_write(0, 0x04000242, is_upper ? for_engine_b : for_capture, 1); // bank C: the lower half
    dev_video_write(0, 0x04000243, is_upper ? for_capture : for_engine_b, 1); // bank D: the upper half
    const uint32_t bank = is_upper ? 0x00030000 : 0x00020000;
    const uint32_t mix = !is_scene_picture() ? 0x01000010 : picture < first_mixed_picture ? 0x40000010 : 0x40000808;
    dev_video_write(0, 0x04000064, 0x80300000 | bank | mix, 4);
}

// The list has one colour over the whole width: the sides must be what the DS has at its own edges.
bool is_continued(const uint32_t* scene, int row) {
    const auto colour = [&](int column) { return scene[row * two_screen_scene::width + column] & 0xffffffu; };
    const uint32_t ds_edge = colour(two_screen_scene::side_width);
    return ds_edge != 0 && colour(0) == ds_edge && colour(two_screen_scene::side_width - 1) == ds_edge &&
           colour(two_screen_scene::width - 1) == ds_edge;
}

std::vector<uint32_t> middle_of(const uint32_t* scene) {
    std::vector<uint32_t> middle;
    for (int row = 0; row < two_screen_scene::rows; ++row) {
        const uint32_t* first = scene + row * two_screen_scene::width + two_screen_scene::side_width;
        middle.insert(middle.end(), first, first + two_screen_scene::ds_width);
    }
    return middle;
}

// What the game compares before it loads a state (dev_snapshot.inc): the sections, the size of those that never change
// it, and the width.
struct Outline : DevSnap {
    std::string text;
};
std::string outline_of_state() {
    Outline outline;
    outline.saving = 1;
    outline.keep_save = 0;
    outline.fail = dev_fail;
    outline.blob = [](DevSnap* snap, const char* name, void* data, size_t size) {
        std::string& text = static_cast<Outline*>(snap)->text;
        text += std::string(name) + ' ' + std::to_string(size) + '\n';
        if (std::string(name) == "width") {
            text.append(static_cast<const char*>(data), size);
        }
    };
    outline.vblob = [](DevSnap* snap, const char* name, const void* data, size_t size, const void** loaded) {
        static_cast<Outline*>(snap)->text += std::string(name) + '\n';
        if (loaded) {
            *loaded = data;
        }
        return size;
    };
    dev_video_snapshot(&outline);
    dev_geometry_snapshot(&outline);
    return outline.text;
}

struct Pictures {
    std::vector<uint32_t> ds;
    std::vector<int> scenes;
    int changes = 0; // of the scene
};

Pictures play(bool is_wide_view, int stopped_after) {
    Pictures result;
    std::vector<uint32_t> middle_before(two_screen_scene::rows * two_screen_scene::ds_width); // a scene starts black
    std::string outline_before;
    start();
    dev_geometry_set_scene_view(is_wide_view);
    for (picture = 1; picture <= pictures; ++picture) {
        if (picture != late_picture) {
            write_registers();
        }
        if (picture > stopped_after) {
            dev_video_write(0, 0x04000064, 0, 4); // broken off in the middle
        }
        if (picture == picture_without_new_list) {
            write_3d(0x04000350, 0x011f0000); // a 3D setting only: the last list is drawn again
        } else if (picture != late_picture) {
            draw_list();
        }
        dev_video_time(static_cast<uint64_t>(ticks_per_line) * (lines_per_picture * static_cast<uint64_t>(picture) - 1));
        for (int screen = 0; screen < 2; ++screen) {
            const uint32_t* pixels = nds_gpu2d_framebuffer(screen);
            result.ds.insert(result.ds.end(), pixels, pixels + 256 * 192);
        }
        unsigned width = 0, height = 0;
        const uint32_t* scene = dev_video_two_screen_scene(&width, &height);
        result.scenes.push_back(scene != nullptr);
        if (scene) {
            CHECK(width == 684 && height == 384);
            const std::vector<uint32_t> middle = middle_of(scene);
            constexpr int both_screens = 2 * 256 * 192;
            const auto now = result.ds.end() - both_screens;
            const bool is_ds_picture = std::equal(middle.begin(), middle.end(), now);
            const bool is_the_one_before = picture > 1 && std::equal(middle.begin(), middle.end(), now - both_screens);
            CHECK(is_ds_picture || is_the_one_before || middle == middle_before); // one of the DS, or still the last one
            result.changes += middle != middle_before;
            middle_before = middle;
            const bool is_wide_by_now = picture > first_mixed_picture + 2;
            CHECK(!is_wide_by_now || (is_continued(scene, 100) && is_continued(scene, 300)));
        }
        CHECK(dev_geometry_width() == 342);
        outline_before = outline_before.empty() ? outline_of_state() : outline_before;
        CHECK(outline_of_state() == outline_before); // a state saved in the summon loads outside it, and the other way
    }
    dev_video_shutdown();
    return result;
}

void check_view(int stopped_after) {
    const Pictures dual = play(false, stopped_after);
    const Pictures wide = play(true, stopped_after);
    picture = -1;
    CHECK(dual.ds == wide.ds);
    CHECK(std::count(dual.scenes.begin(), dual.scenes.end(), 1) == 0);
    CHECK(wide.changes >= 2 && dual.changes == 0);
    for (int i = 0; i < pictures; ++i) {
        picture = i + 1;
        CHECK(wide.scenes[static_cast<size_t>(i)] == (is_scene_picture() && picture <= stopped_after));
    }
}

void set_environment(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "1");
#else
    setenv(name, "1", 1);
#endif
}

} // namespace

int main() {
    set_environment("IVALICE_DEV_WIDE");
    set_environment("IVALICE_DEV_WIDE_EFFECTS");
    check_view(pictures);
    check_view(first_scene_picture + 4);
    std::printf("two screen device: ok\n");
    return 0;
}
