// The Config page grows over the map with its content on it from the first picture, in the pictures in
// which the game's own two boxes grow, and shrinks with them again. All data here is made up.
#include "../runtime/dev_system_transition.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace opening = viewer_config_opening;
namespace transition = viewer_system_transition;
using opening::Canvas;
using transition::Page;
using viewer_clan::Rect;

constexpr int page_width = viewer_clan::width;
constexpr int page_height = viewer_clan::height;
constexpr int wide_width = 342;
constexpr uint32_t map_colour = 0x55452c;
constexpr uint32_t clear = viewer_system_menu::transparent;

// The steps in which the game's boxes grow and shrink: {help bar, settings}.
struct Step {
    int help;
    int settings;
};
constexpr Step opening_steps[] = {{768, 0},     {1536, 0},    {2304, 0},    {3072, 0},    {3840, 768},
                                  {4096, 1536}, {4096, 2304}, {4096, 3072}, {4096, 3840}, {4096, 4096}};
constexpr Step closing_steps[] = {{3328, 3328}, {2560, 2560}, {1792, 1792}, {1024, 1024}, {256, 256}};

// The menu's notes as recorded on the big world map, and the kept register of the game's task that points to
// them. On an area map the same register leads to 0x02163548.
constexpr uint32_t menu_task_register = 0x02161b98;
constexpr uint32_t menu_notes = 0x02163598;
constexpr uint32_t chosen_values = menu_notes + 0x40;

struct GameMemory {
    static constexpr uint32_t base = 0x02000000;
    static constexpr uint32_t manager = 0x02001000;
    static constexpr uint32_t settings_window = 0x02002000;
    static constexpr uint32_t help_window = 0x02003000;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x400000);

    opening::Ram ram() const { return {bytes.data()}; }
    void put8(uint32_t address, unsigned value) { bytes[address - base] = static_cast<uint8_t>(value); }
    void put16(uint32_t address, unsigned value) {
        put8(address, value & 255);
        put8(address + 1, value >> 8 & 255);
    }
    void put32(uint32_t address, uint32_t value) {
        put16(address, value & 0xffff);
        put16(address + 2, value >> 16);
    }

    void put_window(uint32_t window, const Rect& box) {
        put32(window + opening::window_in_use, 1);
        put16(window + opening::window_left, static_cast<unsigned>(box.x));
        put16(window + opening::window_top, static_cast<unsigned>(box.y));
        put16(window + opening::window_width, static_cast<unsigned>(box.w));
        put16(window + opening::window_height, static_cast<unsigned>(box.h));
    }

    // A loaded message group: the number of messages, 10 bytes for each, then the texts.
    void put_group(int slot, uint32_t data, int group, const std::vector<std::string>& texts) {
        const uint32_t place = 0x0212e4e8 + 32 * static_cast<uint32_t>(slot);
        put16(place + 4, static_cast<unsigned>(group * 1000));
        put32(place + 0x10, data);
        put16(data, static_cast<unsigned>(texts.size()));
        uint32_t offset = 2 + 10 * static_cast<uint32_t>(texts.size());
        for (uint32_t i = 0; i < texts.size(); ++i) {
            const uint32_t length = static_cast<uint32_t>(texts[i].size()) + 1;
            put32(data + 2 + 10 * i, length);
            put32(data + 6 + 10 * i, offset);
            std::copy(texts[i].begin(), texts[i].end(), bytes.begin() + (data - base + offset));
            offset += length;
        }
    }

    void open_menu(const Rect& settings_box, int chosen_row) {
        put32(opening::window_list_address, manager);
        put32(manager, settings_window);
        put32(settings_window + opening::window_next, help_window);
        put_window(settings_window, settings_box);
        put_window(help_window, {2, 128, 252, 40});
        put16(settings_window + opening::window_rows, 0x0404);
        put8(settings_window + opening::window_chosen_row, static_cast<unsigned>(chosen_row));

        // Letter 1 is the space, 2 an ordinary letter; 0xc0 0 a new line, 0xcb 2 the direction symbol.
        const std::string word(6, '\2');
        put_group(0, 0x02010000, 9, {word, word + word, word + "\1" + word});
        put_group(1, 0x02020000, 37, {word + "\1\xcb\2\1" + word + std::string("\xc0\0", 2) + word, word});
        put32(menu_task_register, menu_notes);
        for (uint32_t row = 0; row < 4; ++row) {
            const uint32_t notes = menu_notes + 8 * row;
            put16(notes, 9000);
            put16(notes + 2, 9001);
            put16(notes + 4, 9002);
            put16(menu_notes + 0x20 + 4 * row, 37000);
            put16(menu_notes + 0x20 + 4 * row + 2, 37001);
        }
    }

    void set_scale(const Step& step) {
        put32(help_window + opening::window_scale, static_cast<uint32_t>(step.help));
        put32(settings_window + opening::window_scale, static_cast<uint32_t>(step.settings));
    }
};

// Letters of 7 columns: a block of ink with an outline around it. The first one is the empty space.
static viewer_law::Assets make_letters() {
    constexpr int letter_rows = 10;
    std::string characters = " ";
    for (int code = 'A'; code <= 'Z'; ++code) {
        characters += static_cast<char>(code);
    }
    characters += "<>";
    const size_t count = characters.size();
    std::vector<uint8_t> image(2 + 4 * count, 0);
    image[0] = static_cast<uint8_t>(count);
    const auto append_word = [&](uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            image.push_back(static_cast<uint8_t>(value >> (8 * i)));
        }
    };
    for (size_t i = 0; i < count; ++i) {
        const size_t start = image.size();
        for (size_t k = 0; k < 4; ++k) {
            image[2 + 4 * i + k] = static_cast<uint8_t>(start >> (8 * k));
        }
        image.insert(image.end(), {4 + 4 * letter_rows, 3 << 4, 0, 0});
        for (int row = 0; row < letter_rows; ++row) {
            uint32_t levels = 0;
            for (int x = 0; x < 7 && i > 0; ++x) {
                const bool is_ink = x > 0 && x < 6 && row > 0 && row < letter_rows - 1;
                levels |= (is_ink ? 3u : 1u) << (2 * x);
            }
            append_word(levels);
        }
    }
    const std::vector<uint8_t> table(characters.begin(), characters.end());
    const std::vector<uint8_t> widths(2 + count, 7);
    viewer_law::Assets assets;
    CHECK(assets.font.set(image.data(), image.size(), table.data(), table.size(), widths.data(), widths.size()));
    return assets;
}

// The window as the player sees it: the game's screens one picture behind its memory.
struct Viewer {
    viewer_law::Assets assets = make_letters();
    transition::State state;
    Canvas lower = Canvas(256 * 192, map_colour);
    Canvas wide = Canvas(static_cast<size_t>(wide_width) * 192, map_colour);
    Canvas canvas;
    viewer_clan::Layout hits;

    Page show(const GameMemory& memory, Page settled = Page::none, bool first_picture = false) {
        state.config_motion.read(memory.ram(), first_picture);
        const viewer_clan::DrawData data{&assets};
        return transition::step(state, settled, lower.data(), lower.data(), wide.data(), wide_width, canvas,
                                hits, data, nullptr, {}, {}, memory.ram());
    }
    // The rim of the game's B button at the edge of the picture; `still_to_go`: how far it has yet to slide.
    void put_back_button(int still_to_go = 0) {
        constexpr int middle_row = 10;
        std::fill(wide.begin(), wide.end(), map_colour);
        wide[wide_width - 1] = 0x652c0c;
        uint32_t* left_end = wide.data() + (middle_row + 1) * wide_width - 32 + still_to_go;
        left_end[0] = 0;
        left_end[1] = 0xf7be45;
    }
};

static bool is_same_or_clear(const Canvas& shown, const Canvas& page, const Rect& inside) {
    for (int y = inside.y; y < inside.y + inside.h; ++y) {
        for (int x = inside.x; x < inside.x + inside.w; ++x) {
            const size_t at = static_cast<size_t>(y * page_width + x);
            if (shown[at] != page[at]) {
                return false;
            }
        }
    }
    return true;
}

// The game's box at this scale, in places of our page (the 16:9 picture is shown 9/8 as large).
static Rect box_on_page(const Rect& box, int scale) {
    const int middle_x = page_width / 2;
    const int middle_y = (2 * box.y + box.h) * 9 / 16;
    const int half_width = box.w * scale * 9 / (16 * 4096) + 1;
    const int half_height = box.h * scale * 9 / (16 * 4096) + 1;
    return {middle_x - half_width, middle_y - half_height, 2 * half_width, 2 * half_height};
}

static bool is_covered(const Canvas& shown, const Rect& area) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            if (shown[static_cast<size_t>(y * page_width + x)] == clear) {
                return false;
            }
        }
    }
    return true;
}

static int count_opaque(const Canvas& shown) {
    return static_cast<int>(shown.size() - static_cast<size_t>(std::count(shown.begin(), shown.end(), clear)));
}

static void check_opening(const Rect& settings_box) {
    GameMemory memory;
    Viewer viewer;
    viewer.put_back_button();
    viewer.state.last = Page::menu;
    CHECK(viewer.show(memory) == Page::none);

    // The game makes its windows; its screens show them one picture later.
    memory.open_menu(settings_box, 0);
    memory.set_scale(opening_steps[0]);
    CHECK(viewer.show(memory) == Page::none);

    std::vector<Canvas> pictures;
    for (const Step& step : opening_steps) {
        memory.set_scale(&step == &opening_steps[9] ? step : *(&step + 1));
        const Page page = viewer.show(memory);
        CHECK(page == (step.settings == opening::whole ? Page::cover : Page::overlay));
        CHECK(viewer.state.config_shown && viewer.hits.pieces.empty());
        pictures.push_back(viewer.canvas);
        CHECK(is_covered(viewer.canvas, box_on_page({2, 128, 252, 40}, step.help)));
        if (step.settings > 0) {
            CHECK(is_covered(viewer.canvas, box_on_page(settings_box, step.settings)));
        }
    }
    const Canvas& whole_page = pictures.back();
    CHECK(count_opaque(whole_page) == page_width * page_height);

    // It only grows, and what it uncovers is already the finished page: words, values and help.
    int before = 0;
    for (size_t i = 0; i + 1 < pictures.size(); ++i) {
        const int now = count_opaque(pictures[i]);
        CHECK(now > before);
        before = now;
        const opening::Boxes boxes{settings_box, opening_steps[i].settings, opening_steps[i].help, 0};
        const Rect outline = opening::page_outline(opening::page_growth(boxes));
        CHECK(is_same_or_clear(pictures[i], whole_page,
                               {outline.x + 12, outline.y + 21, outline.w - 24, outline.h - 45}));
    }
}

// The page told from memory and the page composed from the game's finished picture are the same, so there is
// no step when one follows the other. The game's help bar as recorded in the wide picture: from where to where its
// inside goes, and where the words of the DS screen's column 0 would be.
struct HelpBar {
    int first;
    int end;
    int words_from;
};
constexpr HelpBar big_map_bar{48, 294, 43};
constexpr HelpBar area_map_bar{5, 337, 0};

static void check_same_as_finished_page(const Rect& settings_box, const HelpBar& bar) {
    GameMemory memory;
    Viewer viewer;
    viewer.put_back_button();
    memory.open_menu(settings_box, 2);
    memory.put32(chosen_values + 4, 1);
    memory.put32(chosen_values + 8, 1);
    memory.set_scale({4096, 4096});
    viewer.show(memory);
    CHECK(viewer.show(memory) == Page::cover);
    const Canvas from_memory = viewer.canvas;

    const opening::Boxes boxes = opening::read_boxes(memory.ram());
    opening::Words words;
    CHECK(opening::read_words(memory.ram(), 2, words));
    const Canvas lower = opening::paint_lower_screen(memory.ram(), viewer.assets.font, boxes, words);
    constexpr int words_inside = 5; // of the DS bar, whose inside is 246 wide
    constexpr int words_width = 246;
    // Beside the help bar lies the map, here with the colour of the letters in it.
    Canvas wide(static_cast<size_t>(wide_width) * 192, viewer_system_config::ground);
    constexpr uint32_t letter_colour = 0xdfd7cf;
    for (size_t i = 0; i < wide.size(); i += 5) {
        wide[i] = letter_colour;
    }
    for (int y = 132; y < 164; ++y) {
        const auto row = wide.begin() + y * wide_width;
        std::fill(row + bar.first, row + bar.end, viewer_system_config::ground);
        std::copy_n(lower.begin() + y * 256 + words_inside, words_width, row + bar.words_from + words_inside);
    }
    const auto rim_row = wide.begin() + 130 * wide_width;
    std::fill(rim_row + bar.first, rim_row + bar.end, 0xef6545);
    for (int y = 0; y < 20; ++y) {
        std::copy_n(viewer.wide.begin() + y * wide_width, wide_width, wide.begin() + y * wide_width);
    }
    Canvas finished;
    viewer_clan::Layout hits;
    opening::Motion motion;
    for (int picture = 0; picture < 3; ++picture) {
        motion.read(memory.ram());
    }
    CHECK(opening::draw_settled_page(motion, lower.data(), {wide.data(), wide_width}, nullptr, {&viewer.assets},
                                     finished, hits));
    CHECK(finished == from_memory);
    CHECK(!hits.pieces.empty());

    Viewer restored;
    restored.put_back_button();
    CHECK(restored.show(memory, Page::none, true) == Page::cover);
    CHECK(restored.canvas == finished);
    CHECK(restored.show(memory) == Page::cover);
    CHECK(restored.canvas == finished);
    CHECK(!restored.state.config_motion.is_settled());
    restored.show(memory);
    CHECK(restored.state.config_motion.is_settled());

    opening::Motion first;
    memory.put8(viewer_slot_pages::screen_brightness, 0xff);
    first.read(memory.ram(), true);
    CHECK(!first.boxes_to_draw().is_open());
    memory.put8(viewer_slot_pages::screen_brightness, 0);
    memory.set_scale({2048, 2048});
    first = {};
    first.read(memory.ram(), true);
    CHECK(!first.boxes_to_draw().is_open());
}

static void check_closing(const Rect& settings_box) {
    GameMemory memory;
    Viewer viewer;
    memory.open_menu(settings_box, 1);
    memory.set_scale({4096, 4096});
    viewer.show(memory);
    viewer.show(memory);
    viewer.canvas.assign(page_width * page_height, 0x123456); // the settled page
    CHECK(viewer.show(memory, Page::config) == Page::config);

    int before = page_width * page_height;
    for (const Step& step : closing_steps) {
        memory.set_scale(step);
        viewer.show(memory, &step == &closing_steps[0] ? Page::config : Page::none);
        if (&step == &closing_steps[0]) {
            continue; // the screen still shows the whole menu
        }
        const Step& on_screen = *(&step - 1);
        CHECK(viewer.state.config_shown);
        CHECK(count_opaque(viewer.canvas) < before);
        CHECK(std::count(viewer.canvas.begin(), viewer.canvas.end(), 0x123456u) == 0);
        CHECK(is_covered(viewer.canvas, box_on_page({2, 128, 252, 40}, on_screen.help)));
        CHECK(is_covered(viewer.canvas, box_on_page(settings_box, on_screen.settings)));
        before = count_opaque(viewer.canvas);
    }
    memory.set_scale({0, 0});
    CHECK(viewer.show(memory) == Page::overlay);
    CHECK(viewer.show(memory) == Page::none); // the bare map, as on the DS
}

// The B button slides in after the help bar. Our page never shows a part of it.
static void check_sliding_back_button() {
    GameMemory memory;
    memory.open_menu({31, 24, 193, 81}, 0);
    memory.set_scale({4096, 4096});
    const auto picture_with_button = [&](int still_to_go) {
        Viewer viewer;
        viewer.put_back_button(still_to_go);
        viewer.show(memory);
        CHECK(viewer.show(memory) == Page::cover);
        return viewer.canvas;
    };
    Viewer without_button;
    without_button.show(memory);
    without_button.show(memory);
    CHECK(picture_with_button(5) == without_button.canvas);
    CHECK(picture_with_button(0) != without_button.canvas);
}

// Back to System: the game's System box is a single dot for some pictures before it grows. Our card is not
// there yet either; it comes with the growing box.
static void check_return_to_system() {
    constexpr uint32_t box_ground = 0x963c2c;
    GameMemory memory; // no window is open
    Viewer viewer;
    viewer.state.last = Page::config;
    viewer.lower[32 * 256 + 216] = box_ground;
    CHECK(viewer.show(memory) == Page::none);
    CHECK(viewer.show(memory) == Page::none);
    for (int y = 27; y < 36; ++y) {
        std::fill_n(viewer.lower.begin() + y * 256 + 210, 12, box_ground);
    }
    CHECK(viewer.show(memory) == Page::overlay && !viewer.state.config_shown);
    CHECK(count_opaque(viewer.canvas) > 0);
}

// A value that is neither of the two: the page stays away instead of showing a guess.
static void check_unknown_value() {
    GameMemory memory;
    Viewer viewer;
    memory.open_menu({31, 24, 193, 81}, 0);
    memory.put32(chosen_values, 2);
    memory.set_scale({2304, 0});
    viewer.show(memory);
    CHECK(viewer.show(memory) == Page::none && !viewer.state.config_shown);
}

// The register belongs to another task or to none: no page, and nothing read outside the memory.
static void check_notes_not_found() {
    for (const uint32_t register_value : {0u, 0xffffffffu, 0x02161b60u}) {
        GameMemory memory;
        memory.open_menu({31, 24, 193, 81}, 0);
        memory.put32(menu_task_register, register_value);
        opening::Words words;
        CHECK(!opening::read_words(memory.ram(), 0, words));
    }
}

// The game fades with the menu open (a soft reset): the whole boxes do not bring our bright page back.
static void check_fade() {
    GameMemory memory;
    Viewer viewer;
    memory.open_menu({31, 24, 193, 81}, 0);
    memory.set_scale({4096, 4096});
    viewer.show(memory);
    viewer.canvas.assign(page_width * page_height, 0);
    viewer.show(memory, Page::config);
    CHECK(viewer.show(memory) == Page::none);
}

// Memory alone says when the page takes over from the growing one: one picture after both boxes are whole on the screen,
// when the game has written the words. It goes with the first picture of a smaller box, and stays away in a fade.
static void check_settled_from_memory() {
    GameMemory memory;
    opening::Motion motion;
    const auto is_settled_after = [&](const Step& step) {
        memory.set_scale(step);
        motion.read(memory.ram());
        return motion.is_settled();
    };
    memory.open_menu({31, 24, 193, 81}, 0);
    CHECK(!is_settled_after({4096, 3840}));
    CHECK(!is_settled_after({4096, 4096})); // on the screen: 3840
    CHECK(!is_settled_after({4096, 4096})); // on the screen: whole, without words
    CHECK(is_settled_after({4096, 4096}));

    // The cursor is on the next row in memory; the screen shows that one picture later.
    memory.put8(GameMemory::settings_window + opening::window_chosen_row, 1);
    CHECK(is_settled_after({4096, 4096}) && motion.on_screen.chosen_row == 0);
    CHECK(is_settled_after({4096, 4096}) && motion.on_screen.chosen_row == 1);

    memory.put8(viewer_slot_pages::screen_brightness, 0xff); // a sixteenth darker
    CHECK(is_settled_after({4096, 4096}));
    CHECK(!is_settled_after({4096, 4096}));
    memory.put8(viewer_slot_pages::screen_brightness, 0);
    CHECK(!is_settled_after({4096, 4096}));
    CHECK(is_settled_after({3328, 3328}));
    CHECK(!is_settled_after({2560, 2560}));
}

// How many pictures show our page while the menu opens, stands and closes.
struct ShownPictures {
    int moving = 0;
    int standing = 0;
};

static ShownPictures count_pictures_with_page(uint32_t battle_word) {
    constexpr uint32_t battle_word_address = 0x0212ee24;
    GameMemory memory;
    Viewer viewer;
    viewer.put_back_button();
    memory.put32(battle_word_address, battle_word);
    memory.open_menu({31, 24, 193, 81}, 0);

    ShownPictures shown;
    const auto show = [&](const Step& step) {
        memory.set_scale(step);
        shown.moving += viewer.show(memory) != Page::none;
        Canvas canvas;
        viewer_clan::Layout hits;
        shown.standing += opening::draw_settled_page(viewer.state.config_motion, viewer.lower.data(),
                                                     {viewer.wide.data(), wide_width}, nullptr, {&viewer.assets},
                                                     canvas, hits);
    };
    for (const Step& step : opening_steps) {
        show(step);
    }
    for (int picture = 0; picture < 5; ++picture) {
        show({4096, 4096});
    }
    for (const Step& step : closing_steps) {
        show(step);
    }
    return shown;
}

// In a battle the game's own two boxes stay, from the first picture to the last. Memory has the same two windows there.
static void check_battle_keeps_its_own_boxes() {
    constexpr uint32_t no_battle = 0;
    constexpr uint32_t turn_in_battle = 0x01000002; // as recorded with the menu open
    const ShownPictures on_map = count_pictures_with_page(no_battle);
    CHECK(on_map.moving > 0 && on_map.standing > 0);
    const ShownPictures in_battle = count_pictures_with_page(turn_in_battle);
    CHECK(in_battle.moving == 0 && in_battle.standing == 0);
}

int main() {
    const Rect english_box{31, 24, 193, 81}; // French as well
    const Rect spanish_box{19, 24, 218, 81};
    for (const Rect& box : {english_box, spanish_box}) {
        check_opening(box);
        check_same_as_finished_page(box, big_map_bar);
        check_same_as_finished_page(box, area_map_bar);
        check_closing(box);
    }
    check_sliding_back_button();
    check_return_to_system();
    check_unknown_value();
    check_notes_not_found();
    check_fade();
    check_settled_from_memory();
    check_battle_keeps_its_own_boxes();
    std::puts("config opening: ok");
    return 0;
}
