#pragma once
// The Shop's Buy and Sell in the 16:9 window: which page stands on the card, and how it comes and goes. The window
// calls State::update() with every picture of the two DS screens. dev_shop_list_page.hpp draws the parts of the page.
// The page is always drawn from the last DS list that was complete, with the DS upper screen as it is now. So the list
// stands still while L or R change something beside it, and no older state of the page can come back.
#include "dev_box_content.hpp"
#include "dev_item_text_wait.hpp"
#include "dev_money_line.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_page_under_message.hpp"
#include "dev_shop_arriving_list.hpp"
#include "dev_shop_cards.hpp"
#include "dev_shop_resume.hpp"
#include "dev_shop_list_page.hpp"

namespace viewer_shop_list_page {

class State {
public:
    bool visible = false;
    viewer_message_layer::ShownByPage messages; // the ones this page draws: over its rows, and Help on Item Info
    bool is_room_only = false; // the canvas shows the shop without the card: it has not come yet, or has slid away
    Canvas canvas;
    Layout hits;

    bool confirm_at(int x, int y) const {
        constexpr int button_height = 16;
        return confirm_width > 0 && x >= action_x && x < action_x + confirm_width && y >= buttons_y &&
            y < buttons_y + button_height;
    }

    // The page began in the middle of a visit, as after a loaded state, so the shop was never seen without the game's
    // list. The window then has the scene drawn without the game's windows, until update() has got it.
    bool needs_bare_scene() const { return is_visit_loaded || (visible && !has_room); }

    void reset() { *this = {}; }

    // A state was just loaded. Asking for that scene now gives it to the first picture already.
    void prepare_for_loaded_state(const uint8_t* ram) {
        is_visit_loaded = viewer_shop::merchant_visit({ram}, 0, true).list != 0;
    }

    // `is_bare_scene`: `wide` was drawn without the game's windows.
    void update(Screen upper, Screen lower, Screen wide, int stride, const viewer_shop::Tracker& shop,
                const viewer_law::Assets& assets, const uint8_t* ram = nullptr, bool is_bare_scene = false,
                uint64_t frame = 0) {
        is_visit_loaded = false;
        if (!upper || !lower || !assets.font.ok() || shop.unit_list || !shop.visit.list) {
            if (visible) {
                reset();
            }
            was_outside_visit = !shop.visit.list;
            return;
        }
        change.begin_picture(canvas);
        disable_touch();
        messages.clear();
        help.follow({ram});
        update_page(upper, under_message.follow(lower, {ram}, frame), wide, stride, is_bare_scene, shop,
                    DrawData{&assets}, frame);
        messages.add(under_message.names());
        if (change.end_picture(page_kind, canvas)) {
            disable_touch();
        }
        if (under_message.message().size) {
            draw_message(lower, under_message.message());
        }
    }

private:
    // R turns the one into the other. The card slides up and down by itself.
    enum PageKind { sliding_card = viewer_pages::SoftPageChange::own_motion, list_page, item_info_page };

    static constexpr int ds_pixels = 256 * 192;
    static constexpr int ds_list_y = 24; // where the game's list stands

    void disable_touch() {
        hits.pieces.clear();
        confirm_width = 0;
    }

    void update_page(Screen upper, Screen lower, Screen wide, int stride, bool is_bare_scene,
                     const viewer_shop::Tracker& shop, const DrawData& draw, uint64_t frame) {
        is_room_only = false;
        if (shop.visit.list != visit.list || shop.visit.mode != visit.mode) {
            begin_visit(lower, wide, stride, shop);
        }
        if (!has_room && is_bare_scene && wide) {
            take_room(wide, stride);
        }
        money.observe(lower);
        const int info_x = viewer_shop_cards::info_left(lower);
        const bool has_info = info_x > 0;
        const bool has_list = viewer_shop::buy_list(lower) && !has_info;
        const bool is_between_pages = shop.stock_info_open && !list_screen.empty();
        if (has_info || has_list) {
            is_card_in_place = true;
        } else if (!is_between_pages && viewer_shop_cards::moving_list_top(lower) > ds_list_y) {
            is_card_in_place = false;
        }
        if (!is_card_in_place) {
            draw_sliding_card(lower, draw);
        } else if (has_info && info_x <= viewer_shop_cards::settled_info_left) {
            const uint32_t mode = static_cast<uint32_t>(shop.visit.mode);
            const uint32_t id = shop.detail_ready && shop.item.ok ? static_cast<uint32_t>(shop.item.id) : 0;
            if (frame && list_screen.empty()) {
                take_covered_list(id, mode, frame);
            }
            show_item_info(upper, lower, shop, draw);
            if (frame) shop_resume::stock.remember(&list_screen, room, id, mode, frame);
        } else if (has_list) {
            show_list(upper, lower, shop, draw, frame);
        } else if (is_between_pages) {
            draw_list_page(upper, nullptr, shop, draw);
            disable_touch();
            keep_page(list_page);
        } else {
            hold_page(); // for instance while the game darkens the screen
        }
    }

    void keep_page(PageKind kind) {
        page = canvas;
        page_kind = kind;
    }
    void hold_page() { canvas = page.empty() ? background : page; }

    void begin_visit(Screen lower, Screen wide, int stride, const viewer_shop::Tracker& shop) {
        visible = true;
        visit = shop.visit;
        is_card_in_place = false;
        has_whole_strip = false;
        list_screen.clear();
        arriving.clear();
        text_wait.forget();
        page.clear();
        if (!has_room) {
            constexpr uint32_t night_blue = 0x162334;
            background.assign(static_cast<size_t>(viewer_clan::width * viewer_clan::height), night_blue);
            room = background;
        }
        if (was_outside_visit) { // so the game's list is not on the screen yet
            const bool has_wide = wide && stride >= 256;
            take_room(has_wide ? wide : lower, has_wide ? stride : 256);
        }
        was_outside_visit = false;
    }

    // Every saved page starts with the same opaque card. Its colours can match the shop behind it.
    static void copy_card(const Canvas& source, Canvas& destination, int rows_down) {
        constexpr int width = viewer_clan::width;
        const int rows = std::min(card.h, viewer_clan::height - card.y - rows_down);
        for (int row = 0; row < rows; ++row) {
            const int inset = viewer_clan::rounded_inset(row, card.h, viewer_clan::card_outer_radius);
            const int start = (card.y + row) * width + card.x + inset;
            std::copy_n(source.begin() + start, card.w - 2 * inset, destination.begin() + start + rows_down * width);
        }
    }

    void take_room(Screen scene, int scene_columns) {
        copy_room(scene, scene_columns);
        room = background;
        viewer_shop_cards::frame_room(room, background, 0);
        Canvas refreshed;
        for (Canvas* const kept : {&page, &arrived_page}) {
            if (!kept->empty()) {
                refreshed = room;
                copy_card(*kept, refreshed, 0);
                kept->swap(refreshed);
            }
        }
        has_room = true;
    }

    // The scene as high as the window, in its own proportions.
    void copy_room(Screen scene, int scene_columns) {
        constexpr int ds_rows = 192;
        const int shown_columns =
            std::min(viewer_clan::width, (scene_columns * viewer_clan::height + ds_rows / 2) / ds_rows);
        const int margin = (viewer_clan::width - shown_columns) / 2;
        for (int y = 0; y < viewer_clan::height; ++y) {
            const int scene_y = y * ds_rows / viewer_clan::height;
            for (int x = 0; x < shown_columns; ++x) {
                background[static_cast<size_t>(y * viewer_clan::width + margin + x)] =
                    scene[scene_y * scene_columns + x * scene_columns / shown_columns];
            }
        }
    }

    // The list under Item Info or under the box with the number, from a loaded state.
    void take_covered_list(uint32_t id, uint32_t mode, uint64_t frame) {
        shop_resume::stock.take(list_screen, room, id, mode, frame);
        if (!list_screen.empty()) money.observe(list_screen.data());
        has_whole_strip = !list_screen.empty() && viewer_shop_cards::category_offset(list_screen.data()) == 0;
    }

    void show_item_info(Screen upper, Screen lower, const viewer_shop::Tracker& shop, const DrawData& draw) {
        if (!shop.detail_ready) {
            hold_page();
            return;
        }
        draw_item_info(upper, lower, shop, draw);
        keep_page(item_info_page);
    }

    void show_list(Screen upper, Screen lower, const viewer_shop::Tracker& shop, const DrawData& draw, uint64_t frame) {
        const bool has_box = viewer_shop_cards::quantity(lower);
        if (frame && shop.detail_ready && shop.item.ok) {
            auto& stock = shop_resume::stock;
            const auto mode = static_cast<uint32_t>(shop.visit.mode);
            const auto id = static_cast<uint32_t>(shop.item.id);
            if (has_box && list_screen.empty()) {
                take_covered_list(id, mode, frame);
            }
            if (has_room) stock.remember(has_box ? &list_screen : nullptr, room, id, mode, frame);
            else if (!has_box && stock.list.empty()) stock.take(list_screen, room, id, mode, frame);
        }
        if (has_box && list_screen.empty()) {
            list_screen.assign(lower, lower + ds_pixels); // a state from an older version can begin with the box open
        }
        const bool is_complete = !has_box && take_list(lower, draw);
        if (list_screen.empty() || (is_complete && is_text_behind(lower, shop))) {
            hold_page();
            return;
        }
        const bool has_just_arrived = page_kind == sliding_card && !page.empty();
        if (has_just_arrived) {
            arrived_page = page;
            arrived_light = 0;
        }
        const auto draw_page = [&] { draw_list_page(upper, has_box ? lower : nullptr, shop, draw); };
        if (arrived_light < full_arrived_light) {
            ++arrived_light;
            canvas = arrived_page;
            jobs_page::draw_with_light(canvas, arrived_light, full_arrived_light, draw_page);
        } else {
            draw_page();
        }
        if (!is_complete && !has_box) {
            disable_touch(); // parts of the game's page are still on their way
        }
        keep_page(list_page);
    }

    // Keeps the DS list when all its parts stand in their places: the panel with the party's money and the strip of
    // categories slide in by themselves. The strip comes down once more after R, and the page has it all that time.
    bool take_list(Screen lower, const DrawData& draw) {
        const int money_y = viewer_money::gil_y(lower);
        if (money_y < 0 || viewer_shop_cards::quantity_sliding(lower)) {
            return false;
        }
        if (!list_screen.empty() && !is_money_in_place(lower, money_y, draw.language())) {
            return false;
        }
        const int strip_offset = viewer_shop_cards::category_offset(lower);
        if (has_whole_strip && strip_offset < 0) {
            return false;
        }
        has_whole_strip = strip_offset == 0;
        list_screen.assign(lower, lower + ds_pixels);
        return true;
    }

    static bool is_money_in_place(Screen lower, int money_y, dev_game_language::Language language) {
        constexpr uint32_t gold = 0xffcf55;
        constexpr uint32_t outline = 0x551400;
        const int row = money_y + 5;
        if (language == dev_game_language::Language::english) {
            return viewer_shop::px(lower, 167, row) == gold && viewer_shop::px(lower, 251, row) == outline;
        }
        const int coin_x = language == dev_game_language::Language::french ? 162 : 156;
        return viewer_money::coin_left(lower, row) == coin_x && viewer_shop::px(lower, 254, row) == outline;
    }

    bool is_text_behind(Screen lower, const viewer_shop::Tracker& shop) {
        const int text_y = viewer_money::gil_y(lower) + 12;
        const uint32_t text = viewer_item_text::letters_key(lower, text_y, viewer_item_text::shop_letter);
        return text_wait.is_text_behind(shop.item.id, text) && !page.empty();
    }

    int row_count() const {
        const int list_end_y = viewer_money::gil_y(list_screen.data());
        return std::clamp((list_end_y - viewer_shop::list_icon_y) / viewer_shop::list_row_h, 0,
                          viewer_shop::list_rows);
    }

    static int chosen_row(Screen list, int rows) {
        int chosen = -1;
        for (int row = 0; row < rows; ++row) {
            if (viewer_shop_cards::row_selected(list, viewer_shop::list_icon_y + viewer_shop::list_row_h * row)) {
                chosen = row;
            }
        }
        return chosen;
    }

    const char* verb(const DrawData& draw) const {
        return draw.word(visit.mode == viewer_shop::Mode::sell ? viewer_words::sell : viewer_words::buy);
    }

    // `box_screen` has the game's box that asks how many; nullptr without it.
    void draw_list_page(Screen upper, Screen box_screen, const viewer_shop::Tracker& shop, const DrawData& draw) {
        constexpr int rows_under_box = 2;
        const Screen list = list_screen.data();
        const int rows_on_ds = row_count();
        const int chosen = chosen_row(list, rows_on_ds);
        const bool is_english = draw.language() == dev_game_language::Language::english;
        canvas = room;
        draw_card(canvas, draw, verb(draw));
        viewer_shop_cards::category(list, canvas, hits, categories_x(draw, verb(draw)), title_bar.y + 2);
        const bool has_values = shop.detail_ready && (shop.item.ok || chosen >= 0);
        draw_right_part(canvas, upper, list, chosen, draw, shop.item, has_values);
        viewer_shop_cards::StockRows rows(list, list, draw, open_page);
        draw_list(canvas, hits, rows, rows_on_ds, chosen, box_screen ? rows_under_box : 0);
        draw_description(canvas, list, shop.item, description());
        if (box_screen) {
            viewer_shop_cards::quantity_beside_jobs(box_screen, canvas, hits, draw);
        } else {
            viewer_shop_cards::shoulders(list, canvas, hits, shoulders_x, buttons_y, is_english);
        }
        draw_money(canvas, draw, money, box_screen ? shoulders_x : shoulders_end_x(list, is_english));
        viewer_shop_cards::action(canvas, draw, action_x, buttons_y, verb(draw));
        viewer_shop_cards::back(list, canvas, hits, back_x, buttons_y);
        if (shop.detail_ready && (chosen >= 0 || box_screen)) {
            confirm_width = 23 + viewer_shop_cards::advance(draw, verb(draw));
        }
    }

    void draw_item_info(Screen upper, Screen lower, const viewer_shop::Tracker& shop, const DrawData& draw) {
        const bool has_list = !list_screen.empty(); // not when a saved state begins on this page
        const Screen list = has_list ? list_screen.data() : lower;
        const int chosen = has_list ? chosen_row(list, row_count()) : -1;
        canvas = room;
        draw_card(canvas, draw, draw.word(viewer_words::item_info));
        draw_right_part(canvas, upper, list, chosen, draw, shop.item, true);
        draw_ability_panel(lower, list, chosen, shop.item, draw);
        draw_description(canvas, list, shop.item, has_list ? description() : viewer_shop_cards::Description{});
        const bool is_english = draw.language() == dev_game_language::Language::english;
        viewer_shop_cards::shoulders(lower, canvas, hits, shoulders_x, buttons_y, is_english);
        viewer_shop_cards::help_button(lower, canvas, hits, is_english);
        const viewer_prompt::Prompt& window = help.on_screen();
        const bool has_words = viewer_shop_cards::help_box(lower);
        if (has_words || window.scale > 0) {
            draw_help(lower, window.scale > 0 ? window.scale : viewer_prompt::full, has_words);
        }
        messages.add(help.names());
    }

    viewer_shop_cards::Description description() const {
        return viewer_shop_cards::find_description(list_screen.data(), viewer_money::gil_y(list_screen.data()));
    }

    void draw_ability_panel(Screen lower, Screen list, int chosen, const Item& item, const DrawData& draw) {
        viewer_item_ability_panel::Panel panel(canvas, hits, draw.assets, viewer_item_ability_panel::on_tall_card);
        const auto draw_icon = [&](int x, int y) {
            if (chosen >= 0) {
                const int ds_y = viewer_shop::list_icon_y + viewer_shop::list_row_h * chosen;
                viewer_shop_cards::stock_icon(list, canvas, *draw.assets, ds_y, x, y);
            }
        };
        const bool may_teach = item.ok && !item.plain;
        panel.draw(item.name, lower, draw_icon, may_teach ? viewer_shop_cards::teaches_none(draw, true) : "");
    }

    // The box grows and shrinks with the game's own one. Its words come when it is whole.
    void draw_help(Screen lower, int size, bool has_words) {
        constexpr Rect box{60, 73, 264, 58};
        constexpr Rect ds_text{6, 8, 245, 45}; // from edge to edge: the longest French line ends at column 250
        constexpr Rect ds_touch{6, 6, 244, 49};
        constexpr int smallest_h = 7;
        hits.pieces.clear();
        const Rect now = viewer_prompt::grown(box, size);
        if (now.h >= smallest_h) {
            draw_red_box(now, 5);
        }
        if (size == viewer_prompt::full && has_words) {
            viewer_shop_cards::ink(lower, canvas, ds_text, 69, 80, viewer_box_content::is_in_red_box);
            hits.map(ds_touch, 69, 79);
        }
    }

    void draw_red_box(Rect box, int corner) {
        viewer_clan::rounded(canvas, box.x, box.y, box.w, box.h, corner, 0x653425);
        viewer_clan::rounded(canvas, box.x + 1, box.y + 1, box.w - 2, box.h - 2, corner - 1, 0x963c2c);
    }

    // The game's message in the middle of the card, growing and shrinking with the game's own window. Nothing behind it
    // can be touched.
    void draw_message(Screen lower, const viewer_page_under_message::MessageWindow& message) {
        constexpr int margin = 4;
        constexpr int middle_y = 125;
        constexpr int smallest_w = 16;
        constexpr int smallest_h = 7;
        const Rect words = viewer_page_under_message::inside_of(message);
        const Rect whole{(viewer_clan::width - words.w) / 2 - margin, middle_y - words.h / 2 - margin,
                         words.w + 2 * margin, words.h + 2 * margin};
        const Rect box = viewer_prompt::grown(whole, message.size);
        disable_touch();
        if (box.w >= smallest_w && box.h >= smallest_h) {
            draw_red_box(box, 5);
        }
        if (message.size == viewer_prompt::full) {
            viewer_shop_cards::ink(lower, canvas, words, whole.x + margin, whole.y + margin,
                                   viewer_shop_cards::lettering);
            hits.map(words, whole.x + margin, whole.y + margin);
        }
    }

    // The card follows the game's list. That goes 168 rows down; ours goes a little farther, beyond the window's edge.
    void draw_sliding_card(Screen lower, const DrawData& draw) {
        constexpr int ds_way = 168;
        constexpr int way = 223;
        page_kind = sliding_card;
        const int list_y = viewer_shop_cards::moving_list_top(lower);
        canvas = background;
        is_room_only = list_y < 0;
        if (is_room_only) {
            return;
        }
        const int rows_down = (list_y - ds_list_y) * way / ds_way;
        viewer_shop_cards::frame_room(canvas, background, rows_down);
        if (list_screen.empty()) {
            draw_arriving_page(lower, list_y - ds_list_y, draw);
        }
        copy_card(page, canvas, rows_down);
    }

    // The first time there is no complete list yet: only the rows that can be seen so far.
    void draw_arriving_page(Screen lower, int distance, const DrawData& draw) {
        arriving.add(lower, distance);
        const Screen list = arriving.screen.data();
        int rows_seen = 0;
        while (rows_seen < viewer_shop::list_rows && is_row_whole(list, rows_seen, distance)) {
            ++rows_seen;
        }
        Layout no_touch;
        page = room;
        draw_card(page, draw, verb(draw));
        viewer_shop_cards::StockRows rows(list, list, draw, open_page);
        draw_list(page, no_touch, rows, rows_seen, chosen_row(list, rows_seen), 0);
        viewer_clan::band(page, 13, jobs_page::description_line_y, 358, 1, line_brown);
    }

    static bool is_row_whole(Screen list, int row, int distance) {
        constexpr int row_height = 16;
        const int y = viewer_shop::list_icon_y + viewer_shop::list_row_h * row;
        return y + distance + row_height <= 192 && viewer_shop_cards::row_present(list, y);
    }

    // The game's Help window. The screens show the memory of one picture before.
    class HelpWindow {
    public:
        void follow(const viewer_shop::Ram& memory) {
            shown = in_memory;
            in_memory = memory.p ? viewer_prompt::find(memory) : viewer_prompt::Prompt{};
        }
        const viewer_prompt::Prompt& on_screen() const { return shown; } // scale 0: there is none
        viewer_message_layer::ShownByPage names() const {
            viewer_message_layer::ShownByPage result;
            result.add(shown.window);
            result.add(in_memory.window);
            return result;
        }

    private:
        viewer_prompt::Prompt shown;
        viewer_prompt::Prompt in_memory;
    };

    // When the card has come up it has only the list. The other parts come in over these pictures.
    static constexpr int full_arrived_light = 8;

    viewer_shop::Visit visit{};
    int confirm_width = 0;
    int arrived_light = full_arrived_light;
    PageKind page_kind = sliding_card;
    bool is_card_in_place = false;
    bool was_outside_visit = false; // in the last picture the player was at the counter
    bool has_room = false;
    bool is_visit_loaded = false; // and update() has not seen it yet
    bool has_whole_strip = false;
    Canvas background; // the shop's room
    Canvas room;       // the same behind the card at rest
    Canvas page;       // the last whole page
    Canvas arrived_page; // the card with nothing but the list
    Canvas list_screen; // the DS lower screen with the last complete list
    viewer_shop_cards::ArrivingList arriving;
    viewer_money::Money money;
    viewer_item_text::TextWait text_wait;
    viewer_page_under_message::PageUnderMessage under_message;
    HelpWindow help;
    viewer_pages::SoftPageChange change;
};

} // namespace viewer_shop_list_page
