#pragma once
// The battle's Unit Info: one wide panel over the lower left corner of the battlefield, its size, its place and its
// slide. Called by the two window files; dev_battle_unit_info.hpp writes its words in French and Spanish.
#include "dev_battle_unit_blocks.hpp"
#include "dev_ui_fade.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_fitting_room {

// At the left the header and the values, at the right EQUIPMENT and ABILITIES. The panel leaves the game's description
// and its UNIT MENU free. "Wide" is this panel, "page" the narrow page its blocks come from.
constexpr int wide_gap = 4, wide_border = 2;
constexpr int wide_equipment_y = 3, wide_abilities_y = page_columns_h + 5; // the right column's two headings
constexpr int wide_page_h = page_columns_y + page_columns_h + 4;           // 191: header + stats
static_assert(page_columns_h + 5 + (page_h - page_abilities_y) <= wide_page_h, "right column fits");

inline int wide_page_w(int page_width) { return 2 * page_width + wide_gap; }

// The colours of the game's UNIT MENU card. Pixels that are wide_clear are not drawn.
constexpr uint32_t wide_fill = 0x084d69, wide_bevel = 0x108e92, wide_outline = 0x100804, wide_clear = 0xff000000u;
// The empty slot on the blue page and on the teal panel.
constexpr uint32_t page_slot_blue = 0x185abd, wide_slot = 0x08697d;

// Its one free corner is cut like the UNIT MENU card's.
inline dev_ui_fade::Shape wide_shape(int panel_width, int panel_height) {
    dev_ui_fade::Shape shape;
    shape.w = panel_width;
    shape.h = panel_height;
    shape.left = false;
    shape.bottom = false;
    shape.tr = dev_ui_fade::Corner::chamfer;
    return shape;
}

// The panel while it is made: its blocks are copied from the narrow page, then it gets the UNIT MENU card's look.
struct WidePanel {
    uint32_t* pixels;
    int page_width;
    int width = wide_page_w(page_width);
    int right_column = page_width + wide_gap;
    uint32_t page_blue = viewer_shop::unit_info_colour(viewer_shop::c_fill);

    uint32_t& at(int x, int y) { return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + x]; }

    void copy_blocks(const std::vector<uint32_t>& page) {
        constexpr int border = wide_border; // the panel's own edge takes these columns of each block
        const int half = page_width / 2, block_width = page_width - 2 * border;
        std::fill_n(pixels, static_cast<size_t>(width) * wide_page_h, page_blue);
        const viewer_layout::Rect header{border, border, block_width, page_columns_y - border};
        const viewer_layout::Rect values{border, page_columns_y, half - 1 - border, page_columns_h};
        const viewer_layout::Rect equipment{half + 2, page_columns_y - 2, page_width - border - half - 2,
                                            page_columns_h + 2};
        const viewer_layout::Rect abilities{border, page_abilities_y, block_width, page_h - page_abilities_y};
        copy(page, header, border, border);
        copy(page, values, border, page_columns_y);
        copy(page, equipment, right_column, wide_equipment_y - 2);
        copy(page, abilities, right_column, wide_abilities_y);
    }

    void copy(const std::vector<uint32_t>& page, const viewer_layout::Rect& block, int to_x, int to_y) {
        for (int y = 0; y < block.h; ++y) {
            for (int x = 0; x < block.w; ++x) {
                at(to_x + x, to_y + y) = page[static_cast<size_t>((block.y + y) * page_width + block.x + x)];
            }
        }
    }

    // The page ends a long name with a dot at its narrow column. Here there is room beside it.
    void write_long_names(const Tracker& tracker) {
        const int room = page_width - 5 - (page_width / 2 + 4 + 18), x = right_column + 20;
        const viewer_shop::Canvas canvas{pixels, width, wide_page_h};
        for (int slot = 0; slot < equipment_slots; ++slot) {
            const Item& item = tracker.equipment[slot];
            if (!item.ok || viewer_shop::text_w(item.name) - 1 <= room) {
                continue;
            }
            const int y = wide_equipment_y + page_header_h + 5 + slot * page_item_row;
            canvas.box(x, y, room + 4, viewer_shop::glyph_rows, page_blue);
            canvas.text(x, y, item.name, viewer_shop::c_text, width - 8);
            const viewer_layout::Rect name{x, y, width - 6 - x, viewer_shop::glyph_rows + 1};
            change_colour(name, viewer_shop::c_shadow, viewer_shop::unit_info_colour(viewer_shop::c_shadow));
        }
    }

    // Its teal, its dark outline with two light lines, and its cut corner at the top right. The panel comes from the
    // left edge of the field and stands on the lower one: no frame there.
    void look_like_menu_card() {
        change_colour({0, 0, width, wide_page_h}, page_blue, wide_fill);
        change_colour({right_column, 1, width - right_column, page_columns_h + 2}, page_slot_blue, wide_slot);
        dev_ui_fade::frame(pixels, wide_shape(width, wide_page_h), wide_fill, wide_outline, wide_bevel, wide_clear);
    }

    void change_colour(const viewer_layout::Rect& area, uint32_t from, uint32_t to) {
        for (int y = area.y; y < area.y + area.h; ++y) {
            for (int x = area.x; x < area.x + area.w; ++x) {
                if (at(x, y) == from) {
                    at(x, y) = to;
                }
            }
        }
    }
};

inline void render_wide(const Tracker& tracker, uint32_t* out, int page_width,
                        const viewer_shop::ItemIcons* icons = nullptr, const viewer_shop::IconMemory* memory = nullptr,
                        const viewer_shop::PageArt* art = nullptr, bool words = true) {
    if (!out || page_width <= 0) {
        return;
    }
    WidePanel panel{out, page_width};
    panel.copy_blocks(unit_page(tracker, page_width, icons, memory, art, words));
    if (words) {
        panel.write_long_names(tracker);
    }
    panel.look_like_menu_card();
}

// The panel's size in a window: the width of its page in page pixels, and how many window pixels `scale_rows` rows of
// the page take. It is the size of the party's Unit Info page beside a 4:3 picture, with a small margin round both. At
// 1280x720 a page pixel is exactly two window pixels.
struct PanelScale {
    int page_w = 0, height = 0;

    bool ok() const { return height > 0; }
};

constexpr int scale_rows = 320, narrowest_page = 184, widest_page = 200;

inline PanelScale panel_scale(int window_w, int window_h) {
    const int margin = window_h / 50;
    const int page_share = window_w * 30 / 100;
    const viewer_layout::Rect picture =
        viewer_layout::fit(0, 0, std::max(0, window_w - page_share - 3 * margin), window_h);
    if (picture.h <= 0) {
        return {};
    }
    const int room = std::max(0, window_w - picture.w - 3 * margin);
    const int page_w = static_cast<int>(static_cast<int64_t>(room) * scale_rows / picture.h);
    return {std::clamp(page_w, narrowest_page, widest_page), picture.h};
}

// Where the wide panel lies over the 16:9 battlefield `field` (window pixels): flush with its left and bottom edges.
inline viewer_layout::Rect battle_page_rect(const viewer_layout::Rect& field, const PanelScale& scale) {
    if (field.w <= 0) {
        return {};
    }
    const int w = static_cast<int>(static_cast<int64_t>(wide_page_w(scale.page_w)) * scale.height / scale_rows);
    const int h = static_cast<int>(static_cast<int64_t>(wide_page_h) * scale.height / scale_rows);
    return {field.x, field.y + field.h - h, w, h};
}

// The panel slides in and out, one step for each picture of the game. It is drawn anew only while the game's page is in
// full light, and it leaves as soon as that page begins to go dark.
struct BattlePageSlide {
    unsigned slide = 0;  // 0 = out of sight .. frames = fully in
    bool redraw = false; // this frame: copy the game's page into the panel

    void step(bool page, int fade, unsigned frames) {
        redraw = page && fade >= 256;
        if (redraw && slide < frames) {
            ++slide;
        } else if (!redraw && slide > 0) {
            --slide;
        }
    }
};

} // namespace viewer_fitting_room
