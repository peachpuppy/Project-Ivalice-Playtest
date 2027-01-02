#pragma once
#include "dev_message_text.hpp"
#include "dev_slot_pages.hpp"
#include "dev_system_config.hpp"
#include "dev_system_menu.hpp"
#include "dev_window_hud.hpp"

// The Config page while it opens and closes. The game lets two empty boxes grow over the map, a help bar
// and the settings, and writes their words when they have their full size. Everything these words say is
// in memory from the first picture, so our page grows over the map with its content already on it, and
// shrinks the same way. dev_system_transition.hpp asks for it between the System card and the settled page.
//
// The settled page is here too (draw_settled_page, called by both windows). Memory says that it is up, where its box
// stands and which row is chosen. The words, the dots and the B button are copied from the game's screens.
namespace viewer_config_opening {
using Ram = viewer_shop::Ram;
using Canvas = std::vector<uint32_t>;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_clan::Rect;

// ---- what the game's memory says -----------------------------------------------------------------

// The list of the game's windows: a pointer to the first one. Offsets in a window:
constexpr uint32_t window_list_address = 0x021299ec;
constexpr uint32_t window_next = 0x004;
constexpr uint32_t window_left = 0x010;
constexpr uint32_t window_top = 0x012;
constexpr uint32_t window_width = 0x014;
constexpr uint32_t window_height = 0x016;
constexpr uint32_t window_scale = 0x1a8;        // 0 to 4096 while it opens, back to 0 while it closes
constexpr uint32_t window_in_use = 0x270;       // 0: free
constexpr uint32_t window_rows = 0x68c;         // two bytes, both the number of rows to choose from
constexpr uint32_t window_chosen_row = 0x68e;
constexpr uint32_t window_bytes = 0x834;
constexpr int window_limit = 64;
constexpr int whole = 4096;

// The Config menu's own notes, filled before its boxes begin to grow. For each of the four settings the
// message numbers of its two values and of its name (four half-words), then for each setting the help
// texts of its two values, then for each setting which of the two values is chosen (0 or 1).
// Found by changing each setting in turn. They have no fixed place: on the big world map they lie behind
// those of an area map. The menu is a task of the game's own, and while it waits for the next picture the
// registers it had are kept in memory; one of them points to the notes as long as the menu is open.
constexpr uint32_t menu_notes_pointer = 0x02161b98;
constexpr uint32_t help_notes = 0x20;
constexpr uint32_t chosen_values = 0x40;
constexpr uint32_t menu_notes_bytes = 0x50;
constexpr int setting_count = 4;
constexpr int value_count = 2;

// A message number is its group times 1000 plus its place in the group.
constexpr int messages_per_group = 1000;
constexpr int menu_word_group = 9;
constexpr int help_group = 37;

struct Boxes {
    Rect settings{};
    int settings_scale = 0;
    int help_scale = 0;
    int chosen_row = -1;
    int light = 0; // of the lower screen: 0 black, 16 full

    bool is_open() const { return settings.w > 0; }
    bool is_whole() const { return is_open() && settings_scale == whole && help_scale == whole; }
    bool is_moving() const { return is_open() && !is_whole() && settings_scale + help_scale > 0; }
};

// In a battle our page stays away on purpose. The game's own two boxes show everything there, the battle stays visible
// around them, and they look like the other boxes of that menu (Quick Save, Return to Title). In memory the two
// windows are the same as on the map, and the settled page also expects the map's red box: in the teal one of a battle
// it copied pieces of the ground and lost the help text.
inline bool is_in_battle(Ram ram) {
    return viewer_hud::battle_phase(ram.u32(viewer_hud::battle_phase_addr)).known;
}

// The two boxes wherever they are open, in a battle as well.
inline Boxes find_boxes(Ram ram) {
    constexpr uint16_t four_rows = 0x0404;
    Boxes found;
    uint32_t window = ram.u32(ram.u32(window_list_address));
    for (int count = 0; count < window_limit && window; ++count) {
        if (window % 4 != 0 || !ram.ok(window, window_bytes)) {
            return {};
        }
        const Rect box{ram.u16(window + window_left), ram.u16(window + window_top),
                       ram.u16(window + window_width), ram.u16(window + window_height)};
        const int scale = std::min<int>(whole, ram.u16(window + window_scale));
        if (ram.u32(window + window_in_use) != 0) {
            const bool is_settings = box.y == 24 && box.h == 81 && ram.u16(window + window_rows) == four_rows;
            const bool is_help = box.x == 2 && box.y == 128 && box.w == 252 && box.h == 40;
            if (is_settings) {
                found.settings = box;
                found.settings_scale = scale;
                found.chosen_row = ram.u8(window + window_chosen_row);
            } else if (is_help) {
                found.help_scale = scale;
            }
        }
        window = ram.u32(window + window_next);
    }
    found.light = viewer_slot_pages::read_light(ram);
    const bool has_chosen_row = found.chosen_row >= 0 && found.chosen_row < setting_count;
    return has_chosen_row ? found : Boxes{};
}

// The boxes that our own page takes the place of.
inline Boxes read_boxes(Ram ram) { return is_in_battle(ram) ? Boxes{} : find_boxes(ram); }

struct Message {
    uint32_t address = 0;
    uint32_t length = 0;
};

inline Message find_message(Ram ram, int number, int group) {
    const uint32_t data = number / messages_per_group == group ? viewer_message::group_data(ram, group) : 0;
    const int place = number % messages_per_group;
    if (!data || place >= ram.u16(data)) {
        return {};
    }
    const uint32_t entry = data + 2 + 10 * static_cast<uint32_t>(place);
    const Message message{data + ram.u32(entry + 4), ram.u32(entry)};
    return ram.ok(message.address, message.length) ? message : Message{};
}

struct Words {
    std::array<Message, setting_count> names{};
    std::array<Message, setting_count> values{};
    Message help{};
};

// False if the notes are not what this menu writes there: then nothing is drawn, rather than a guess.
inline bool read_words(Ram ram, int chosen_row, Words& words) {
    const uint32_t menu_notes = ram.u32(menu_notes_pointer);
    if (menu_notes % 4 != 0 || !ram.ok(menu_notes, menu_notes_bytes)) {
        return false;
    }
    for (uint32_t row = 0; row < setting_count; ++row) {
        const uint32_t chosen = ram.u32(menu_notes + chosen_values + 4 * row);
        if (chosen >= value_count) {
            return false;
        }
        const uint32_t notes = menu_notes + 8 * row;
        words.values[row] = find_message(ram, ram.u16(notes + 2 * chosen), menu_word_group);
        words.names[row] = find_message(ram, ram.u16(notes + 2 * value_count), menu_word_group);
        if (!words.values[row].address || !words.names[row].address) {
            return false;
        }
        if (static_cast<int>(row) == chosen_row) {
            const uint32_t help_numbers = menu_notes + help_notes + 4 * row;
            words.help = find_message(ram, ram.u16(help_numbers + 2 * chosen), help_group);
        }
    }
    return words.help.address != 0;
}

// ---- the game's lower screen, painted from these words --------------------------------------------

// The finished page is composed from the DS picture (dev_system_config.hpp). While the boxes grow that
// picture has no words yet, so the same picture is painted here and goes through the same code.
constexpr int ds_width = 256;
constexpr int ds_height = 192;
constexpr int line_height = 16;

struct TextColours {
    uint32_t ink;
    uint32_t outline;
};
constexpr TextColours plain_text{0xdfd7cf, 0x3c1c1c};
constexpr TextColours chosen_text{0xffcf6d, 0xff4d0c};

inline void paint_area(Canvas& picture, const Rect& area, uint32_t colour) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        std::fill_n(picture.data() + y * ds_width + area.x, area.w, colour);
    }
}

// The small direction symbol in the help on Cursor Movement: a white cross with its upper arm lit.
constexpr int symbol_width = 16;
inline void draw_direction_symbol(Canvas& picture, int x, int y) {
    constexpr uint32_t black = 0x000000;
    constexpr uint32_t white = 0xffffef;
    constexpr uint32_t shadow = 0x3c3c2c;
    paint_area(picture, {x + 2, y + 11, 13, 1}, shadow);
    paint_area(picture, {x + 5, y + 12, 7, 4}, shadow);
    paint_area(picture, {x + 2, y + 6, 13, 5}, black);
    paint_area(picture, {x + 6, y + 2, 5, 13}, black);
    paint_area(picture, {x + 3, y + 7, 11, 3}, white);
    paint_area(picture, {x + 7, y + 7, 3, 7}, white);
    paint_area(picture, {x + 7, y + 6, 3, 1}, 0xf7961c);
    paint_area(picture, {x + 7, y + 3, 3, 3}, 0xe72c0c);
}

// The mark before a setting: a glowing dot for the chosen row, a dark one for the others.
inline void draw_row_mark(Canvas& picture, int x, int y, bool is_chosen) {
    if (is_chosen) {
        paint_area(picture, {x + 2, y, 4, 8}, 0xff4d0c);
        paint_area(picture, {x + 1, y + 1, 6, 6}, 0xff4d0c);
        paint_area(picture, {x, y + 2, 8, 4}, 0xff4d0c);
        paint_area(picture, {x + 2, y + 1, 4, 6}, 0xff9e34);
        paint_area(picture, {x + 1, y + 2, 6, 4}, 0xff9e34);
        paint_area(picture, {x + 3, y + 2, 2, 4}, 0xffcf55);
        paint_area(picture, {x + 2, y + 3, 4, 2}, 0xffcf55);
        paint_area(picture, {x + 3, y + 3, 2, 2}, 0xffffa6);
        return;
    }
    paint_area(picture, {x + 1, y + 1, 6, 6}, 0x652c24);
    paint_area(picture, {x + 2, y + 1, 4, 6}, 0x4d1c1c);
    paint_area(picture, {x + 1, y + 2, 6, 4}, 0x4d1c1c);
    paint_area(picture, {x + 2, y + 2, 4, 4}, 0x5d2c2c);
}

// Which part of the letters to draw. All outlines of a text come first, so that none covers the ink of
// the letter before it.
enum class Part { outline, ink };

inline void draw_letter(Canvas& picture, const viewer_law::Font& font, int glyph, int x, int y,
                        Part part, uint32_t colour) {
    constexpr int ink_level = 3;
    for (int row = 0; row < line_height; ++row) {
        for (int column = 0; column < line_height && x + column < ds_width; ++column) {
            const int level = font.level(glyph, column, row);
            const Part part_here = level == ink_level ? Part::ink : Part::outline;
            if (level != 0 && part_here == part) {
                picture[static_cast<size_t>((y + row) * ds_width + x + column)] = colour;
            }
        }
    }
}

// Returns the column behind the text (behind its last line, if it has several).
inline int draw_text_part(Canvas& picture, const viewer_law::Font& font, Ram ram, const Message& text,
                          int left, int top, Part part, uint32_t colour) {
    // Bytes from the first control code on have one byte more, their argument.
    constexpr uint8_t first_control_code = 0xc0;
    constexpr uint8_t new_line = 0xc0;
    constexpr uint8_t symbol = 0xcb;
    constexpr uint8_t direction_symbol = 0x02;
    int x = left;
    int y = top;
    for (uint32_t i = 0; i < text.length && y + line_height <= ds_height; ++i) {
        const uint8_t code = ram.u8(text.address + i);
        if (code == 0) {
            break;
        }
        if (code < first_control_code) {
            const int glyph = code - 1; // the font has the letters in the order of the game's own list
            draw_letter(picture, font, glyph, x, y, part, colour);
            x += font.advance(glyph);
            continue;
        }
        ++i;
        const uint8_t argument = ram.u8(text.address + i);
        if (code == new_line) {
            x = left;
            y += line_height;
        } else if (code == symbol && argument == direction_symbol && x + symbol_width <= ds_width) {
            draw_direction_symbol(picture, x, y);
            x += symbol_width;
        }
    }
    return x;
}

inline int draw_text(Canvas& picture, const viewer_law::Font& font, Ram ram, const Message& text,
                     int left, int top, const TextColours& colours) {
    draw_text_part(picture, font, ram, text, left, top, Part::outline, colours.outline);
    return draw_text_part(picture, font, ram, text, left, top, Part::ink, colours.ink);
}

inline Canvas paint_lower_screen(Ram ram, const viewer_law::Font& font, const Boxes& boxes, const Words& words) {
    // Places on the DS screen, the same in every language. Indents are from the left edge of the settings box.
    constexpr int first_row_top = 37;
    constexpr int mark_indent = 6;
    constexpr int mark_drop = 4;           // from the top of its row
    constexpr int name_indent = 16;
    constexpr int name_to_value_gap = 16;  // after the longest name
    constexpr int help_left = 10;
    constexpr int help_top = 132;

    Canvas picture(static_cast<size_t>(ds_width) * ds_height, viewer_system_config::ground);
    const int name_left = boxes.settings.x + name_indent;
    int names_end = name_left;
    for (int row = 0; row < setting_count; ++row) {
        const int top = first_row_top + line_height * row;
        const bool is_chosen = row == boxes.chosen_row;
        const TextColours& colours = is_chosen ? chosen_text : plain_text;
        draw_row_mark(picture, boxes.settings.x + mark_indent, top + mark_drop, is_chosen);
        const int end = draw_text(picture, font, ram, words.names[row], name_left, top, colours);
        names_end = std::max(names_end, end);
    }
    for (int row = 0; row < setting_count; ++row) {
        const int top = first_row_top + line_height * row;
        const TextColours& colours = row == boxes.chosen_row ? chosen_text : plain_text;
        draw_text(picture, font, ram, words.values[row], names_end + name_to_value_gap, top, colours);
    }
    draw_text(picture, font, ram, words.help, help_left, help_top, plain_text);
    return picture;
}

// ---- the page over the map ------------------------------------------------------------------------

// How far the page has grown, 0 to `whole`. The help bar opens first and is much wider than the settings:
// with these shares our page is wider than the bar in every picture, so the game's boxes never show
// beside it.
inline int page_growth(const Boxes& boxes) {
    constexpr int help_share = 4;
    constexpr int settings_share = 1;
    const int sum = help_share * boxes.help_scale + settings_share * boxes.settings_scale;
    return sum / (help_share + settings_share);
}

// The page grows from the line between the middles of the game's two boxes, given here in rows of our page.
// While it closes, both boxes shrink into these two middles at once, and the page has to cover both.
inline Rect page_outline(int growth) {
    constexpr int settings_middle = 72;
    constexpr int help_middle = 167;
    const int half_width = viewer_clan::width / 2 * growth / whole;
    const int top = settings_middle - settings_middle * growth / whole;
    const int bottom = help_middle + (viewer_clan::height - help_middle) * growth / whole;
    return {viewer_clan::width / 2 - half_width, top, 2 * half_width, bottom - top};
}

// Which row (or column) of the whole page stands at row `position` of the smaller one. The frame keeps to
// the moving edges; what is inside stands where it will stay, and is uncovered as the page grows.
struct Edge {
    int start;
    int length;
    int frame_before;
    int frame_after;
    int page_length;

    int page_position(int position) const {
        const int from_start = position - start;
        const int to_end = start + length - position;
        if (from_start < frame_before) {
            return from_start;
        }
        if (to_end <= frame_after) {
            return page_length - to_end;
        }
        return position;
    }
};

inline Canvas cut_to_outline(const Canvas& page, const Rect& outline) {
    // The wooden rim and the edge of the parchment, as dev_system_config.hpp draws them.
    constexpr int side_frame = 12;
    constexpr int top_frame = 21;
    constexpr int bottom_frame = 24;
    const Edge rows{outline.y, outline.h, top_frame, bottom_frame, viewer_clan::height};
    const Edge columns{outline.x, outline.w, side_frame, side_frame, viewer_clan::width};

    Canvas shown(page.size(), viewer_system_menu::transparent);
    for (int y = outline.y; y < outline.y + outline.h; ++y) {
        const uint32_t* page_row = page.data() + rows.page_position(y) * viewer_clan::width;
        uint32_t* shown_row = shown.data() + y * viewer_clan::width;
        for (int x = outline.x; x < outline.x + outline.w; ++x) {
            shown_row[x] = page_row[columns.page_position(x)];
        }
    }
    return shown;
}

// The game's memory is one picture ahead of its screens: what is drawn follows the picture before.
struct Motion {
    Boxes on_screen;
    Boxes in_memory;
    bool has_words = false; // the game writes them into the boxes one picture after both have their full size

    bool show_after_load = false;

    void read(Ram ram, bool first_picture = false) {
        const bool was_whole = on_screen.is_whole();
        on_screen = in_memory;
        in_memory = read_boxes(ram);
        has_words = was_whole && on_screen.is_whole();
        show_after_load = first_picture && in_memory.is_whole() && in_memory.light == viewer_slot_pages::full_light;
    }

    // F8 can start inside Config, with no preceding picture. Draw its complete boxes from memory once.
    // Keep the real one-picture delay for reading the text, which may still be appearing.
    const Boxes& boxes_to_draw() const { return show_after_load ? in_memory : on_screen; }

    // The page stands and takes input. While the game fades with the menu open, the picture stays the game's.
    bool is_settled() const { return has_words && on_screen.light == viewer_slot_pages::full_light; }
};

// The game's 16:9 picture; our page takes the B button from it.
struct WidePicture {
    const uint32_t* pixels;
    int width;
};

// The game slides its B button in from the edge. Our page takes it only when it stands in its place:
// while it moves, its left rim is still further right.
inline bool is_back_button_in_place(const WidePicture& wide) {
    constexpr int button_width = 32;
    constexpr int middle_row = 10;
    constexpr uint32_t right_edge = 0x652c0c;
    constexpr uint32_t rim = 0x000000;
    constexpr uint32_t gold = 0xf7be45;
    const uint32_t* left_end = wide.pixels + (middle_row + 1) * wide.width - button_width;
    return (wide.pixels[wide.width - 1] & 0xffffffu) == right_edge &&
           (left_end[0] & 0xffffffu) == rim && (left_end[1] & 0xffffffu) == gold;
}

// False: not everything it is drawn from is there.
inline bool draw_settled_page(const Motion& motion, const uint32_t* lower, const WidePicture& wide,
                              const uint32_t* parchment, const DrawData& data, Canvas& canvas, Layout& hits) {
    const bool has_wide_picture = wide.pixels && wide.width >= ds_width && wide.width <= 2 * ds_width;
    if (!motion.is_settled() || !has_wide_picture || !data.assets || !data.assets->font.ok()) {
        return false;
    }
    hits.pieces.clear();
    const Boxes& boxes = motion.on_screen;
    const int help_left = viewer_system_config::settings_page(lower, boxes.settings, boxes.chosen_row, parchment, data,
                                                              canvas, hits);
    const viewer_system_config::Columns bar = viewer_system_config::help_bar(wide.pixels, wide.width);
    viewer_system_config::help(wide.pixels, wide.width, bar, canvas, help_left);
    if (is_back_button_in_place(wide)) {
        viewer_system_config::back(wide.pixels, wide.width, canvas, hits);
    }
    return true;
}

// Draws the page in the size the game's boxes have on the screen now. False: not everything is known.
inline bool draw_page(Ram ram, const Boxes& boxes, const WidePicture& wide, const uint32_t* parchment,
                      const DrawData& data, Canvas& canvas) {
    Words words;
    if (!data.assets || !data.assets->font.ok() || !read_words(ram, boxes.chosen_row, words)) {
        return false;
    }
    const Canvas lower = paint_lower_screen(ram, data.assets->font, boxes, words);
    Layout no_input;
    const int help_left = viewer_system_config::settings_page(lower.data(), boxes.settings, boxes.chosen_row,
                                                              parchment, data, canvas, no_input);
    viewer_system_config::help(lower.data(), ds_width, {0, ds_width}, canvas, help_left);
    if (is_back_button_in_place(wide)) {
        viewer_system_config::back(wide.pixels, wide.width, canvas, no_input);
    }
    if (!boxes.is_whole()) {
        canvas = cut_to_outline(canvas, page_outline(page_growth(boxes)));
    }
    return true;
}
} // namespace viewer_config_opening
