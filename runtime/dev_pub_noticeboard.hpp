#pragma once
// The Pub's quest list on our board: the tabs (dev_pub_tabs.hpp), the rows with the cursor, the scroll bar, the paper
// of the selected quest (dev_pub_quest_note.hpp) and the strip with the accepted quests (dev_pub_ledger.hpp).
// draw_board() draws all of it.
#include <array>

#include "dev_pub_drawing.hpp"
#include "dev_pub_footers.hpp"
#include "dev_pub_ledger.hpp"
#include "dev_pub_quest_note.hpp"
#include "dev_pub_tabs.hpp"
#include "dev_quest_signs.hpp"
#include "dev_scroll_bar.hpp"

namespace viewer_pub_cards {

// The selected row is the game's orange pill (its fill above the lettering).
inline int find_selected_row(const DsPicture& ds, Offset panel = {true, 0, 0}) {
    for (int row = 0; row < list_rows; ++row) {
        int pill_pixels = 0;
        for (int x = 12; x < 234; ++x) {
            pill_pixels += ds.at(x + panel.dx, row_top + row * row_step + 3 + panel.dy) == pill_colour;
        }
        if (pill_pixels > 100) {
            return row;
        }
    }
    return -1;
}

// ---- The rows of the list ----
// A column of the DS's list and the first one of it on our card. The places are the same in all three languages.
struct ListColumn {
    int ds_x;
    int columns;
    int x;
};

constexpr std::array<ListColumn, 4> list_headings{{{10, 45, 18}, {149, 28, 133}, {177, 29, 158}, {206, 32, 183}}};
constexpr ListColumn quest_titles{12, 137, 20};
constexpr std::array<ListColumn, 3> quest_numbers{{{153, 22, 138}, {178, 27, 162}, {210, 28, 187}}}; // rank, days, fee
constexpr int list_down_by = 21; // from a row of the DS's list to ours
constexpr Rect ds_quest_bar{240, 44, viewer_scroll_bar::arrow_columns, 112};
constexpr int quest_bar_x = 214;
static_assert(viewer_scroll_bar::canvas_width == width);

// In Current Quests a small picture stands behind the numbers, dark or golden. It has a closed outline, and with it
// reaches from one row above its own row of the list to the last one of it: there only the outline is copied, because
// the picture of the next row can begin in the same row.
constexpr ListColumn quest_sign{206, 26, 183};
constexpr uint32_t quest_sign_outline = 0x14140c;

inline void draw_quest_sign(const DsPicture& ds, Canvas& canvas, int ds_x, int ds_y, int x, int y) {
    const auto is_outline = [](uint32_t pixel) { return pixel == quest_sign_outline; };
    for (const int row : {-1, row_step - 1}) {
        copy_pixels(ds, canvas, {ds_x, ds_y + row, quest_sign.columns, 1}, x, y + row, is_outline);
    }
    for (int row = 0; row < row_step - 1; ++row) {
        int first = quest_sign.columns;
        int last = -1;
        for (int column = 0; column < quest_sign.columns; ++column) {
            if (is_outline(ds.at(ds_x + column, ds_y + row))) {
                first = std::min(first, column);
                last = column;
            }
        }
        if (last >= first) {
            copy_pixels(ds, canvas, {ds_x + first, ds_y + row, last - first + 1, 1}, x + first, y + row,
                        [](uint32_t) { return true; });
        }
    }
}

// `panel` is the way that the list still has to go on the DS. Ours goes `dx` and `dy` at the same time.
inline void draw_quest_row(const DsPicture& ds, Canvas& canvas, int ds_y, bool is_selected, Offset panel, int dx,
                           int dy, bool is_current) {
    constexpr int footer_y = 172; // what is below lies behind the DS's footers, and below our picture
    const int y = ds_y + list_down_by + dy;
    if (is_selected) {
        fill_rounded_rect(canvas, 16 + dx, y + 1, 198, 14, 3, pill_rim_colour);
        fill_rounded_rect(canvas, 17 + dx, y + 2, 196, 12, 3, pill_colour);
    }
    const int rows = std::min(row_step, footer_y - ds_y - panel.dy);
    if (rows <= 0) {
        return;
    }
    const auto copy = [&](ListColumn column) {
        copy_pixels(ds, canvas, {column.ds_x + panel.dx, ds_y + panel.dy, column.columns, rows}, column.x + dx, y,
                    is_letter);
    };
    copy(quest_titles);
    for (const ListColumn& number : quest_numbers) {
        const bool is_fee = &number == &quest_numbers.back();
        if (!is_fee || !is_current) {
            copy(number);
        }
    }
    constexpr Rect tick = viewer_quest_signs::tick;
    const Rect ds_tick{tick.x + panel.dx, ds_y + tick.y + panel.dy, tick.w, tick.h};
    const int title_by = quest_titles.x - quest_titles.ds_x;
    copy_pixels(ds, canvas, ds_tick, tick.x + title_by + dx, y + tick.y, viewer_quest_signs::is_tick);
    if (is_current) {
        draw_quest_sign(ds, canvas, quest_sign.ds_x + panel.dx, ds_y + panel.dy, quest_sign.x + dx, y);
    }
}

// The game draws a bar only when the list has more quests than the page can show. Without `hits` it takes no touch.
inline void draw_quest_bar(const DsPicture& ds, Canvas& canvas, Layout* hits, Offset panel, int dx, int dy) {
    const auto pixel_at = [&](int x, int y) { return ds.at(x + panel.dx, y + panel.dy); };
    if (!viewer_scroll_bar::has_bar(pixel_at, ds_quest_bar)) {
        return;
    }
    const int x = quest_bar_x + dx;
    const int y = ds_quest_bar.y + list_down_by + dy;
    viewer_scroll_bar::draw(pixel_at, ds_quest_bar, canvas, x, y, ds_quest_bar.h, viewer_scroll_bar::brown);
    if (hits) {
        hits->map(ds_quest_bar, x, y);
    }
}

// `takes_touch`: the page is at rest.
inline void draw_quest_list(const DsPicture& ds, Canvas& canvas, Layout& hits, int selected, Offset panel,
                            bool takes_touch, bool is_current) {
    constexpr int ds_heading_y = 30;
    constexpr int our_heading_y = 52;
    constexpr int heading_rows = 10; // room for the accents too
    const int dx = panel.card_dx();
    const int dy = panel.card_rise();
    for (const ListColumn& word : list_headings) {
        const Rect place{word.ds_x + panel.dx, ds_heading_y + panel.dy, word.columns, heading_rows};
        copy_pixels(ds, canvas, place, word.x + dx, our_heading_y + dy,
                    [](uint32_t pixel) { return pixel == heading_colour; });
    }
    for (int row = 0; row < list_rows; ++row) {
        const int ds_y = row_top + row * row_step;
        draw_quest_row(ds, canvas, ds_y, row == selected, panel, dx, dy, is_current);
        if (takes_touch) {
            constexpr int pill_columns = 198;
            constexpr int ds_pill_x = 5;
            hits.map({ds_pill_x, ds_y, pill_columns, row_step}, 16, ds_y + list_down_by);
        }
    }
    draw_quest_bar(ds, canvas, takes_touch ? &hits : nullptr, panel, dx, dy);
}

constexpr int board_bottom = 193; // the first row under the wooden board at its place

// The wooden board with the panel of the list at the left and the paper of the note at the right.
inline void draw_empty_board(Canvas& canvas, int dx, int dy) {
    fill_rounded_rect(canvas, 5 + dx, 23 + dy, 374, 170, 5, 0x2d1d1a);
    fill_rounded_rect(canvas, 6 + dx, 24 + dy, 372, 168, 4, 0x845033);
    fill_rounded_rect(canvas, 7 + dx, 25 + dy, 370, 166, 4, 0xc08b55);
    fill_rounded_rect(canvas, 8 + dx, 26 + dy, 368, 164, 3, 0x71442f);
    fill_rounded_rect(canvas, 10 + dx, 28 + dy, 364, 160, 2, 0x9c603e);

    fill_rounded_rect(canvas, 12 + dx, 31 + dy, 217, 154, 3, 0x49221d);
    fill_rounded_rect(canvas, 13 + dx, 32 + dy, 215, 152, 2, 0xc0875a);
    fill_rounded_rect(canvas, 14 + dx, 33 + dy, 213, 150, 2, panel_colour);
    fill_rounded_rect(canvas, 16 + dx, 35 + dy, 209, 16, 2, 0x682c25);
    fill_rect(canvas, 16 + dx, 50 + dy, 209, 14, 0x53251f);
    fill_rect(canvas, 16 + dx, 63 + dy, 209, 1, 0xc5824d);

    fill_rounded_rect(canvas, 234 + dx, 31 + dy, 137, 151, 3, 0x572f23);
    fill_rounded_rect(canvas, 233 + dx, 30 + dy, 137, 151, 3, 0xb9864e);
    fill_rounded_rect(canvas, 234 + dx, 31 + dy, 135, 149, 2, 0xebd29a);
    fill_rect(canvas, 237 + dx, 34 + dy, 128, 1, 0xf5e1b2);
    for (int i = 0; i < 6; ++i) { // the folded corner
        fill_rect(canvas, 363 + i + dx, 178 - i + dy, 6 - i, 1, 0xb7905c);
    }
}

// The selected row is read as soon as it is whole on the lower screen. Before that the note read last still holds.
inline void draw_note_on_board(const DsPicture& ds, Canvas& canvas, int row, Offset panel, const BoardData& data,
                               Note& note) {
    if (row < 0 || row >= list_rows) {
        return;
    }
    const int ds_y = row_top + row * row_step + panel.dy;
    if (!panel.dx && ds_y >= 0 && ds_y + row_step <= 192) {
        draw_note(ds, note.layer, row, ds_y, panel.dy, data);
        note.row = row;
    }
    if (note.row != row) {
        return;
    }
    const int dx = panel.card_dx();
    const int dy = panel.card_rise();
    for (int y = std::max(30, -dy); y < 182 && y + dy < height; ++y) {
        for (int x = std::max(233, -dx); x < 370 && x + dx < width; ++x) {
            if (const uint32_t pixel = note.layer[static_cast<size_t>(y) * width + x]; pixel != clear) {
                picture_limits::set_page_pixel(canvas, x + dx, y + dy, pixel);
            }
        }
    }
}

// `bar` and `panel`: where the DS's tab bar and list are. Only a page at rest takes a touch.
inline void draw_board(const DsPicture& ds, Canvas& canvas, Layout& hits, int row, Offset bar, Offset panel,
                       const BoardData& data, Note& note, Tabs& tabs, const Ledger& ledger) {
    canvas.assign(static_cast<size_t>(width) * height, clear);
    hits.pieces.clear();
    const bool is_at_rest = bar.rest() && panel.rest();
    // The Sort strip and the B button come and go faster than the board. On the DS they pass over the list. Here they
    // have a place of their own under the board, so they are seen only below its lower edge and never on its rows.
    draw_footers(ds.pixels, canvas, is_at_rest ? &hits : nullptr);
    if (panel.on) {
        const int down_by = panel.card_rise();
        fill_rect(canvas, 0, 0, width, board_bottom + down_by, clear);
        draw_empty_board(canvas, panel.card_dx(), down_by);
        draw_quest_list(ds, canvas, hits, row, panel, is_at_rest, data.is_current);
        draw_note_on_board(ds, canvas, row, panel, data, note);
        // On the DS the tabs have a bar of their own, coming down from the top; here they stand in the panel and travel
        // with it.
        tabs.use(data.is_current);
        tabs.write(data.font, data.tabs);
        tabs.read(ds, bar);
        tabs.draw(canvas, down_by);
        if (is_at_rest) {
            for (const Tabs::Piece& piece : *tabs.pieces) {
                hits.map(piece.ds_place, piece.x, Tabs::card_y);
            }
        }
        draw_ledger(ledger, canvas, false, down_by);
    }
}

} // namespace viewer_pub_cards
