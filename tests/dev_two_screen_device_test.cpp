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
#include <cstring>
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
void rectangle(int x0, int y0, int x1, int y1, uint32_t colour, uint32_t texture = 0, uint32_t depth = 0) {
    const auto across = [](int x) { return static_cast<uint32_t>(x * 4096 / 128 - 4096) & 0xffffu; };
    const auto down = [](int y) { return static_cast<uint32_t>(4096 - y * 4096 / 96) & 0xffffu; };
    command(0x29, 0x001f00c0);
    command(0x2a, texture);
    command(0x20, colour);
    command(0x40, 1);
    const int corners[4][2] = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}};
    for (const auto& corner : corners) {
        command(0x23, (down(corner[1]) << 16) | across(corner[0]));
        command(0x23, depth);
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

// Keep device sections in memory so a load exercises the real device without a game or a state file.
struct DeviceState : DevSnap {
    std::vector<std::string> section_names;
    std::vector<std::string> sections;
    std::string engine;
    std::string scene;
    std::string layout;
    size_t next = 0;

    DeviceState() : DevSnap{} {
        fail = dev_fail;
        blob = [](DevSnap* snap, const char* name, void* data, size_t size) {
            auto& state = *static_cast<DeviceState*>(snap);
            state.layout += std::string(name) + ' ';
            if (snap->saving) {
                state.section_names.emplace_back(name);
                state.sections.emplace_back(static_cast<const char*>(data), size);
                return;
            }
            CHECK(state.next < state.sections.size());
            const auto& section = state.sections[state.next++];
            CHECK(section.size() == size);
            std::copy(section.begin(), section.end(), static_cast<char*>(data));
        };
        vblob = [](DevSnap* snap, const char* name, const void* data, size_t size, const void** loaded) {
            auto& state = *static_cast<DeviceState*>(snap);
            if (std::strcmp(name, "scene") == 0) {
                if (snap->saving && size) {
                    state.scene.assign(static_cast<const char*>(data), size);
                }
                *loaded = state.scene.data();
                return state.scene.size();
            }
            CHECK(std::string(name) == "gpu3d.melonds");
            state.layout += std::string(name) + ' ';
            if (snap->saving) {
                state.engine.assign(static_cast<const char*>(data), size);
            }
            CHECK(!state.engine.empty());
            *loaded = state.engine.data();
            return state.engine.size();
        };
    }

    void save() {
        saving = 1;
        dev_geometry_snapshot(this);
        // DEV_SNAP turns the expression into a name. Renaming a local can break older files.
        CHECK(layout ==
              "done_tokens irq_level fifo_stalled power texture_generation palette_generation early_started "
              "early_frames early_kept early_same early_rerendered machine->ARM9Timestamp width is_in_scene "
              "gpu3d.melonds gpu.CycleCount gpu.VertexPipeline gpu.NormalPipeline gpu.PolygonPipeline "
              "gpu.VertexSlotCounter gpu.VertexSlotsFree gpu.ClipMatrix gpu.ClipMatrixDirty gpu.SpecRecip "
              "gpu.ProjMatrixStackPointer gpu.PosMatrixStackPointer gpu.TexMatrixStackPointer "
              "gpu.RenderFrameIdentical gpu.AbortFrame gpu.Timestamp flat.VRAMFlat_Texture flat.VRAMFlat_TexPal "
              "flat.TextureViewVersion flat.TexPalViewVersion flat.FrozenTextureViews soft.color soft.depth "
              "soft.attr soft.prev_shadow soft.frame_identical ");
    }

    size_t index_of(const char* name) const {
        const auto found = std::find(section_names.begin(), section_names.end(), name);
        CHECK(found != section_names.end());
        return static_cast<size_t>(found - section_names.begin());
    }

    template <class Value>
    Value value_of(const char* name) const {
        const auto& section = sections[index_of(name)];
        CHECK(section.size() == sizeof(Value));
        Value value{};
        std::memcpy(&value, section.data(), sizeof(value));
        return value;
    }

    template <class Value>
    void mark_section(const char* name, Value value) {
        auto& section = sections[index_of(name)];
        CHECK(section.size() == sizeof(value));
        section.assign(reinterpret_cast<const char*>(&value), sizeof(value));
    }

    void restore(bool is_scene) {
        saving = 0;
        const std::string saved_layout = layout;
        layout.clear();
        next = 0;
        dev_geometry_snapshot(this);
        CHECK(layout == saved_layout);
        CHECK(next == sections.size());
        CHECK((dev_geometry_scene_line(0) != nullptr) == is_scene);
        DeviceState restored;
        restored.save();
        CHECK(restored.sections == sections);
    }
};

namespace early_render {

constexpr unsigned picture_rows = 192;
constexpr unsigned vblank_line = picture_rows;
constexpr unsigned render_line = 215;
constexpr uint16_t red_texture = 0x801f;
constexpr uint16_t green_texture = 0x83e0;
constexpr uint16_t blue_texture = 0xfc00;
constexpr uint32_t red_pixel = 0x1f00003f;
constexpr uint32_t green_pixel = 0x1f003f00;
constexpr uint32_t blue_pixel = 0x1f3f0000;
constexpr uint64_t texture_version = 0x100000001;
constexpr uint64_t palette_version = 0x200000003;

void advance_to(unsigned line) {
    const auto first_line = static_cast<uint64_t>(picture - 1) * lines_per_picture;
    dev_video_time((first_line + line) * ticks_per_line);
}

void fill_texture(uint16_t colour) {
    constexpr uint32_t bank_control = 0x04000240; // VRAMCNT_A maps bank A for CPU writes or as texture memory.
    constexpr uint32_t bank_start = 0x06800000; // First texel of bank A in CPU mode.
    constexpr unsigned texels = 8 * 8;
    dev_video_write(0, bank_control, 0x80, 1);
    for (unsigned i = 0; i < texels; ++i) {
        dev_video_write(0, bank_start + 2 * i, colour, 2);
    }
    dev_video_write(0, bank_control, 0x83, 1);
}

void submit_rectangle() {
    constexpr uint32_t direct_colour = 7u << 26; // 8 by 8 direct-colour texture at address zero
    constexpr uint32_t white = 0x7fff;
    rectangle(64 + picture, 48, 192, 144, white, direct_colour);
    command(0x50);
}

// The video clock stays at VBlank. Replace only the 3D device with an older picture, then restore the pending one.
void restore_pending(DeviceState& previous, DeviceState& pending, bool frozen) {
    pending.save();
    CHECK(pending.value_of<bool>("early_started"));
    CHECK(pending.value_of<unsigned>("done_tokens") > 0);
    CHECK(!pending.value_of<bool>("flat.FrozenTextureViews"));
    previous.restore(false);
    CHECK(dev_geometry_line(96)[128] == red_pixel);
    if (frozen) {
        // The full-picture pass normally releases the freeze before returning. Inject it here to test that branch.
        pending.mark_section("flat.TextureViewVersion", texture_version);
        pending.mark_section("flat.TexPalViewVersion", palette_version);
        pending.mark_section("flat.FrozenTextureViews", true);
    }
    pending.restore(false);
    CHECK(dev_geometry_polygons() == 1);
    CHECK(dev_geometry_line(96)[128] == green_pixel);
}

void check_decision(const DeviceState& pending, bool frozen) {
    DeviceState finished;
    finished.save();
    CHECK(!finished.value_of<bool>("early_started"));
    const auto kept = pending.value_of<uint64_t>("early_kept");
    const auto replaced = pending.value_of<uint64_t>("early_rerendered");
    CHECK(finished.value_of<uint64_t>("early_kept") == kept + (frozen ? 1 : 0));
    CHECK(finished.value_of<uint64_t>("early_rerendered") == replaced + (frozen ? 0 : 1));
    CHECK(finished.value_of<bool>("flat.FrozenTextureViews") == frozen);
    if (frozen) {
        CHECK(finished.value_of<uint64_t>("flat.TextureViewVersion") == texture_version);
        CHECK(finished.value_of<uint64_t>("flat.TexPalViewVersion") == palette_version);
        finished.mark_section("flat.FrozenTextureViews", false);
        finished.restore(false);
    }
}

using Pixels = std::vector<uint32_t>;

Pixels read_picture(uint32_t expected) {
    constexpr unsigned columns = 256;
    Pixels pixels;
    pixels.reserve(columns * picture_rows);
    for (unsigned y = 0; y < picture_rows; ++y) {
        const uint32_t* row = dev_geometry_line(static_cast<int>(y));
        pixels.insert(pixels.end(), row, row + columns);
    }
    CHECK(pixels[96 * columns + 128] == expected);
    return pixels;
}

struct Result {
    Pixels changed;
    Pixels next;
};

// Start with red. The second early render sees green, then texture memory changes to blue before line 215.
// The third picture must show blue even if the second kept the frozen green texture.
Result play(bool restore, bool frozen) {
    constexpr uint32_t display_control_3d = 0x04000060; // DISP3DCNT bit 0 enables texture mapping.
    constexpr uint32_t display_control = 0x04000000; // DISPCNT selects the 3D layer on engine A.
    start();
    write_3d(display_control_3d, 1);
    dev_video_write(0, display_control, 0x10108, 4);
    picture = 1;
    fill_texture(red_texture);
    submit_rectangle();
    advance_to(render_line);
    DeviceState previous;
    if (restore) {
        previous.save();
        CHECK(!previous.value_of<bool>("early_started"));
    }

    picture = 2;
    fill_texture(green_texture);
    submit_rectangle();
    advance_to(vblank_line);
    DeviceState pending;
    if (restore) {
        restore_pending(previous, pending, frozen);
    }
    fill_texture(blue_texture);
    advance_to(render_line);
    Result result;
    result.changed = read_picture(frozen ? green_pixel : blue_pixel);
    if (restore) {
        check_decision(pending, frozen);
    }

    picture = 3;
    submit_rectangle();
    advance_to(render_line);
    result.next = read_picture(blue_pixel);
    dev_video_shutdown();
    return result;
}

// The card occupies columns 0..99 in the game and -43..56 in the wide view.
void check_card(uint32_t colour, bool shifted) {
    const auto* row = dev_geometry_line(160);
    CHECK(row[10] == colour);
    CHECK((row[80] & 0xffffffu) == (shifted ? 0u : colour & 0xffffffu));
}

// A snapshot can fall between the layout at VBlank and the redraw at line 215. The window
// request by then applies to the next picture, even if the game uses the same polygon list.
void check_hud_restore(bool placed, bool requested) {
    constexpr unsigned margin = 43;
    constexpr uint32_t card_depth = static_cast<uint32_t>((70000 / 512 - 0x3fff) / 4) & 0xffffu;
    constexpr uint32_t direct_colour = 7u << 26;
    start();
    dev_video_write(0, 0x04000304, 0x020f, 2); // 3D below
    write_3d(0x04000060, 1);
    dev_video_write(0, 0x04000000, 0x10108, 4);
    dev_geometry_set_ui_shift(placed ? margin : 0u);
    picture = 1;
    fill_texture(red_texture);
    rectangle(0, 150, 100, 190, 0x7fff, direct_colour, card_depth);
    command(0x50);
    advance_to(vblank_line);
    unsigned width = 0;
    CHECK(dev_video_window_wide(&width) && width == 342);
    dev_geometry_set_ui_shift(requested ? margin : 0u);
    DeviceState video, pending;
    video.saving = 1;
    dev_video_snapshot(&video);
    pending.save();
    CHECK(pending.value_of<bool>("early_started"));
    check_card(red_pixel, placed);

    dev_geometry_set_ui_shift(requested ? 0u : margin);
    video.saving = 0;
    dev_video_snapshot(&video);
    pending.restore(false);
    dev_video_snapshot_loaded(0);
    check_card(red_pixel, placed);
    fill_texture(blue_texture);
    advance_to(render_line);
    check_card(blue_pixel, placed);
    check_decision(pending, false);

    picture = 2;
    write_3d(0x04000350, 0x011f0000); // new clear polygon ID forces a redraw without a new list
    advance_to(render_line);
    check_card(blue_pixel, requested);
    dev_video_shutdown();
}

// A window that leaves the edge of the 16:9 picture goes back by a few columns in each picture. A loaded state goes on
// with that.
void check_sliding_window_restore() {
    constexpr unsigned side_columns = 43;
    constexpr int last_at_edge = 4;
    constexpr uint32_t window_depth = static_cast<uint32_t>((70000 / 512 - 0x3fff) / 4) & 0xffffu;
    constexpr uint32_t texture = 0x2ee00000;
    start();
    dev_video_write(0, 0x04000304, 0x020f, 2); // 3D below
    dev_video_write(0, 0x04000000, 0x10108, 4);
    dev_geometry_set_presented_ui(0);
    dev_geometry_set_ui_shift(side_columns);
    const auto draw_window = [] {
        const int right = picture <= last_at_edge ? 256 : 240;
        rectangle(right - 60, 30, right, 60, 0x001f, texture, window_depth);
        command(0x50);
    };
    const auto moved_columns = [] {
        const DevUiGroup* groups = nullptr;
        return dev_geometry_ui_groups(&groups) ? groups[0].dx : 0;
    };
    const auto next_picture = [&] {
        draw_window();
        advance_to(vblank_line);
        const int columns = moved_columns();
        advance_to(render_line);
        ++picture;
        return columns;
    };
    int next_columns = 0;
    picture = 1;
    constexpr int latest_picture = 40; // the window waits for some pictures before it moves
    while (picture < latest_picture && (picture <= last_at_edge || next_columns == int(side_columns))) {
        next_columns = next_picture();
    }
    CHECK(next_columns > 0 && next_columns < int(side_columns)); // on its way
    draw_window();
    advance_to(vblank_line);
    const int saved_columns = moved_columns();
    CHECK(dev_video_window_wide(nullptr));
    DeviceState video, pending;
    video.saving = 1;
    dev_video_snapshot(&video);
    pending.save();
    const int saved_at = picture;
    advance_to(render_line);
    ++picture;
    next_columns = next_picture();
    CHECK(next_columns < saved_columns);

    dev_geometry_set_ui_shift(0); // another scene
    next_picture();
    next_picture();
    picture = saved_at;
    video.saving = 0;
    dev_video_snapshot(&video);
    pending.restore(false);
    dev_video_snapshot_loaded(0);
    dev_geometry_set_ui_shift(side_columns);
    CHECK(moved_columns() == saved_columns);
    advance_to(render_line);
    ++picture;
    CHECK(next_picture() == next_columns);
    dev_geometry_set_ui_shift(0);
    dev_video_shutdown();
}

// A page of ours hides the game's window in the 16:9 picture, in a second drawing that no state holds. When F5 came after
// line 192, that drawing was already made for the next picture. Loading must make it again, or the window shows through.
void check_page_restore() {
    constexpr int window_row = 160;
    constexpr int window_column = 50;
    constexpr int scene_row = 50;
    constexpr int scene_column = 200;
    constexpr uint32_t window_depth = static_cast<uint32_t>((70000 / 512 - 0x3fff) / 4) & 0xffffu;
    constexpr uint32_t rgb = 0xffffff;
    start();
    dev_video_write(0, 0x04000304, 0x020f, 2); // 3D below
    dev_video_write(0, 0x04000000, 0x10108, 4);
    dev_geometry_set_ui_shift(0);
    dev_geometry_set_presented_ui(dev_bare_scene_mode);
    const auto draw_page = [] {
        rectangle(180, 30, 220, 70, 0x001f);
        rectangle(20, 150, 100, 190, 0x03e0, 0, window_depth);
        command(0x50);
    };
    const auto check_rows = [] {
        constexpr int margin = 43;
        const uint32_t* row = dev_geometry_wide_line(window_row);
        CHECK(dev_geometry_line(window_row)[window_column] & rgb); // the game still has its window
        CHECK(!(row[margin + window_column] & rgb));
        CHECK(dev_geometry_wide_line(scene_row)[margin + scene_column] & rgb);
        CHECK(dev_geometry_presented_mode() == dev_bare_scene_mode);
    };
    for (picture = 1; picture <= 2; ++picture) {
        draw_page();
        advance_to(render_line);
    }
    picture = 3;
    draw_page();
    advance_to(vblank_line);
    check_rows();
    CHECK(dev_video_window_wide(nullptr));
    DeviceState video, pending;
    video.saving = 1;
    dev_video_snapshot(&video);
    pending.save();
    CHECK(pending.value_of<bool>("early_started"));

    // Another scene without a page, as the title screen of a new process.
    dev_geometry_set_presented_ui(0);
    picture = 4;
    draw_page();
    advance_to(render_line);
    picture = 3;
    video.saving = 0;
    dev_video_snapshot(&video);
    pending.restore(false);
    dev_video_snapshot_loaded(0);
    CHECK(dev_video_restored_request() == dev_bare_scene_mode);
    dev_geometry_set_presented_ui(dev_video_restored_request());
    advance_to(render_line);
    check_rows();
    check_decision(pending, false);
    dev_geometry_set_presented_ui(0);
    dev_video_shutdown();
}

void check_restore(bool frozen) {
    auto expected = play(false, false);
    const auto restored = play(true, frozen);
    if (frozen) {
        // The solid rectangle keeps the old texture, with the same coverage and clear colour.
        std::replace(expected.changed.begin(), expected.changed.end(), blue_pixel, green_pixel);
    }
    CHECK(restored.changed == expected.changed);
    CHECK(restored.next == expected.next);
}

} // namespace early_render

// Return to a normal picture, then restore the scene just before the game reuses its polygon list.
void check_device_restore(DeviceState& ordinary) {
    if (picture == first_scene_picture - 1) {
        ordinary.save();
    }
    if (picture == picture_without_new_list - 1) {
        DeviceState scene;
        scene.save();
        ordinary.restore(false);
        scene.restore(true);
    }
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
    DeviceState ordinary;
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
        if (is_wide_view && stopped_after == pictures) {
            check_device_restore(ordinary);
        }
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

void set_environment(const char* name, const char* value = "1") {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2) {
        const bool frozen = std::strcmp(argv[1], "--frozen-views") == 0;
        CHECK(frozen || std::strcmp(argv[1], "--early-restore") == 0);
        set_environment("IVALICE_DEV_WIDE_GATE", "0");
        early_render::check_restore(frozen);
        if (!frozen) {
            set_environment("IVALICE_DEV_WIDE");
            early_render::check_hud_restore(true, true);
            early_render::check_hud_restore(true, false);
            early_render::check_hud_restore(false, true);
            early_render::check_hud_restore(false, false);
            early_render::check_page_restore();
            early_render::check_sliding_window_restore();
        }
        std::puts("early device restore: ok");
        return 0;
    }
    CHECK(argc == 1);
    set_environment("IVALICE_DEV_WIDE");
    set_environment("IVALICE_DEV_WIDE_EFFECTS");
    check_view(pictures);
    check_view(first_scene_picture + 4);
    std::printf("two screen device: ok\n");
    return 0;
}
