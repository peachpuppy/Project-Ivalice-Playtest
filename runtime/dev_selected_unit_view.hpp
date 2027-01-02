#pragma once
#include "dev_selected_unit_cards.hpp"
#include "dev_selected_unit_sort.hpp"
#include "dev_selected_unit_state.hpp"

namespace viewer_selected_unit {
// The parent command menu has its own lifetime. The roster, item selection,
// and job-change animation can all show the same character outside this menu.
// "View Equipment" and "View Abilities" of a unit that asks to join the clan. We have no page for them yet, and they
// only show what is there: both DS screens stay up, so nothing is missing.
inline bool is_inside_recruit(const viewer_shop::Ram& ram) {
    namespace pages = viewer_unit_pages;
    if (!ram.p || ram.u32(viewer_fitting_room::unit_ptr_addr) != viewer_fitting_room::recruit_addr) {
        return false;
    }
    // Their button line ("Help") is up from the first picture to the last, also between the equipment and an item's
    // page.
    constexpr uint32_t help_line = 0x20;
    constexpr uint32_t is_up = 4;
    const pages::Parts parts = pages::read(ram);
    return parts.ok && parts.line[pages::page_line] == help_line && (parts.line_state[pages::page_line] & is_up) != 0;
}

struct View {
    viewer_shop_cards::Canvas canvas;
    viewer_clan::Layout hits;
    viewer_shop_cards::Canvas next;
    bool visible = false;
    bool interactive = false;
    bool holding_parent = false;
    bool preparing = false;            // request clean geometry only, before the first visible fade row
    viewer_monument::Layouts monument; // the game's own table; reset() keeps it too
    KeyPicture item_key;               // the (X) picture: the same everywhere, so reset() keeps it
    bool entering = false;             // the Unit Menu opens: its command list still waits beyond the edge (why 7)
    bool leaving = false;              // the roster's windows slide out under the card (Item List opens)
    uint32_t unit_record = 0;
    // Sort Units and Dismiss Unit open windows over the Unit Menu (dev_selected_unit_layer.hpp): the page stays under
    // them, without touch targets of its own, from the menu's last picture to its next. As on the DS its description
    // closes for the first window and opens again when the command list is back.
    Description description;
    viewer_message_layer::ShownByPage messages; // the description and the questions this page draws itself
    bool menu_page = false;                     // the last picture was the Unit Menu page (or that page under a layer)
    bool layered = false;                       // a layer has been up and the page's description is not whole again
    int words_open = viewer_prompt::full;
    bool folded = false; // X: the description has closed with the command list; it stays away until its words are back
    // Pictures without a window: 9 before SORT BY, 6 after it, 20 after a dismissal's Yes. After SORT BY nothing more
    // may come: Manual Sort moves the units themselves.
    int gap = 0;
    int max_gap = 30;
    // Sort Units: the panel grows for its list as the command list leaves and shrinks as it comes back, over
    // room_pictures; the row of units makes room at the same pace. The runtime draws a request two pictures later and
    // says what it drew (room_drawn, set by the window), so the panel is never ahead of the units.
    static constexpr int room_pictures = 12;
    bool sorting = false;
    // Manual Sort: the units move by the game's own hand. A on that name, or the wait for the command list running out,
    // means it; once the list is gone the roster's page takes this one's place and the units go back to theirs.
    bool manual = false;
    bool manual_away = false;
    bool list_open = false;
    bool answers = false; // the order question has taken its cursor; before that neither answer is marked, as on the DS
    bool quiet = false;   // SORT BY came back from it: the menu's description and Item List wait for the command list
    static constexpr uint32_t held_buttons = 0x02125fe4; // A = 1
    int room_step = 0;
    int room_full = sort_grown;
    scene_room::Room room_drawn{};

    scene_room::Room room() const {
        // starts and ends gently
        const int t = room_step;
        const int n = room_pictures;
        return {room_full * t * t * (3 * n - 2 * t) / (n * n * n), room_step ? room_full : 0, side()};
    }

    // The formation steps aside for the roster crystal or Manual Sort hand behind the stats panel.
    static constexpr int side_pictures = 8;
    int side_step = 0;
    int side_full = 0;

    int side() const {
        const int t = side_step;
        const int n = side_pictures;
        return side_full * t * t * (3 * n - 2 * t) / (n * n * n);
    }

    void follow_place(const viewer_shop::Ram& memory, const viewer_law::Assets& assets) {
        const bool hidden = behind_stats(hand_place(memory, unit_record));
        if (hidden) {
            side_full = side_for(stats_panel({&assets}));
        }
        side_step = std::clamp(side_step + (hidden ? 1 : -1), 0, side_pictures);
    }

    // When the roster closes, return the same way or give over to SORT BY once it is as wide.
    void leave_side() {
        if (!side_step) {
            return;
        }
        if (room_step && scene_room::shift({room().grown, room_full}, 0).x >= side()) {
            side_step = 0;
        } else if (!room_step || !sorting) {
            --side_step;
        }
    }

    int panel_grown() const { return std::min(room_drawn.grown, room_full); }

    // Another language's names need five rows: known once the list is there. Go on from the height reached.
    void refit(int full) {
        if (full == room_full) {
            return;
        }
        const int now = room().grown;
        room_full = full;
        for (room_step = 0; room_step < room_pictures && room().grown < now;) {
            ++room_step;
        }
    }

    // Below this fade level (of 256) a roster card that cannot be drawn yet is shown black.
    static constexpr int max_dark_level = 96;
    std::vector<uint32_t> faded_upper;
    std::vector<uint32_t> faded_lower;
    std::vector<uint32_t> faded_wide;
    std::vector<uint32_t> faded_floor;
    // Diagnostic (window log): 1 not in the Unit Menu roster, 2 roster busy / no fade, 4 dark stand-in,
    // 5 roster drawn, 6 roster draw failed, 7 command list pre-entry, 8 list not visible, 10 list closing
    // kept, 11 list drawn, 12 list draw failed, 14 windows sliding out: card held, 15 the page under a layer, 16 Manual
    // Sort: the roster's page with Back. (3 and 9, no portrait, are gone: the game's own portrait is part of the
    // picture since v0.4.3 B + rework.)
    int why = 0;
    Language language = Language::english; // of the card drawn last: its buttons' places
    bool has_buttons = true;               // a unit that asks to join the clan has none
    Pills menu_footer{};

    void reset() {
        manual = manual_away = list_open = quiet = answers = false;
        visible = interactive = holding_parent = preparing = entering = leaving = false;
        close_layer();
        description.pixels.clear();
        folded = false;
        hits.pieces.clear();
        unit_record = 0;
        room_step = 0;
        room_full = sort_grown;
        side_step = 0;
        was_folding = -1;
    }

    uint32_t button_at(int x, int y) const {
        if (!interactive || !has_buttons) {
            return 0u;
        }
        constexpr int command_page = 11;
        constexpr int modal_page = 15;
        constexpr int manual_page = 16;
        const auto keys = why == command_page  ? menu_footer
                          : why == modal_page  ? layer_pills(language)
                          : why == manual_page ? manual_pills(language)
                                               : roster_pills_of(language);
        return viewer_selected_unit::key_at(x, y, keys);
    }

    // One picture more once the description has closed: the narrower French list is out by then, and the page would
    // stand with that window's last size until the Item List covers it, Select 9 columns left of its place.
    int was_folding = -1;

    void last_step(State& page) {
        if (!page.visible && page.out && was_folding > 0) {
            page.visible = page.opening = true;
            page.folding = 0;
        }
        was_folding = page.visible ? page.folding : -1;
    }

    void close_layer() {
        menu_page = layered = sorting = false;
        gap = 0;
        max_gap = 30;
        words_open = viewer_prompt::full;
    }

    // Before each picture of a Sort Units visit: one step further open, or shut when the command list is back.
    void step_room(bool open) {
        room_step = std::clamp(room_step + (open ? 1 : -1), 0, room_pictures);
        words_open = viewer_prompt::full - viewer_prompt::full * panel_grown() / room_full;
        if (open && room_step) {
            words_open = std::min(words_open, viewer_prompt::full - viewer_prompt::full * room_step / room_pictures);
        }
        if (!open && !room_step && !panel_grown()) {
            sorting = false;
        }
        if (quiet) {
            words_open = 0;
        }
    }

    // How far a window still has to go, in the panel's own width.
    static int slide_of(int x, int rest) { return panel_travel * std::clamp(x - rest, 0, 256 - rest) / (256 - rest); }

    // The Unit Menu page with the game's window on it, or alone while that window is on its way.
    bool under_layer(const State& page, const Layer& layer, const uint32_t* upper, const uint32_t* lower,
                     const uint32_t* wide, int stride, const viewer_fitting_room::Tracker& t,
                     const viewer_law::Assets& assets, const viewer_shop::IconMemory& icons, const uint8_t* ram) {
        const bool question = layer.kind == Layer::Kind::question;
        const bool order = layer.order;
        const bool open = layer.size == viewer_prompt::full;
        const viewer_clan::DrawData d{&assets};
        std::array<std::string, Layer::rows> names;
        SortGrid grid;
        OrderPlace place;
        Panel panel;
        if (description.ok()) {
            panel.help = description.box_at;
        }
        if (sorting) {
            panel.grown = panel_grown();
            panel.menu = layer.kind == Layer::Kind::none && page.x < 256;
            panel.slide = panel.menu ? slide_of(page.x, page.rest) : 0;
        }
        if (!order || !open) {
            answers = false;
        }
        if (layer.kind == Layer::Kind::sort) {
            if (!list_names(viewer_shop::Ram{ram}, t, layer.label, Layer::rows, names) ||
                !(grid = sort_grid(d, names)).rows) {
                return false;
            }
            refit(grid.grown());
            panel.slide = panel_travel - panel_travel * layer.size / viewer_prompt::full;
            panel.content = [&](Canvas& c) { draw_sort(c, d, layer, names, grid); };
        } else if (order && open) {
            if (!list_names(viewer_shop::Ram{ram}, t, layer.label, layer.texts, names) ||
                !(place = order_place(d, layer, names, room_full)).ok) {
                return false;
            }
            answers |= layer.interactive;
            panel.content = [&](Canvas& c) {
                Layer q = layer;
                if (!answers) {
                    q.row = -1;
                }
                draw_order(c, d, q, names, place);
            };
        }
        panel.farewell = layer.kind == Layer::Kind::farewell;
        has_buttons = has_buttons && !panel.farewell;
        if (!draw(next, hits, t, assets, icons, upper, lower, wide, stride, page, ram, monument, false, &item_key,
                  &description, words_open, panel)) {
            return false;
        }
        hits.pieces.clear();
        if (grid.rows && open) {
            map_sort(hits, layer, grid);
        } else if (order) {
            if (open) {
                map_order(hits, layer, place);
            }
        } else if (question && open) {
            draw_question(next, hits, lower, layer);
        } else if (layer.kind == Layer::Kind::farewell) {
            draw_farewell(next, hits, lower, layer);
        } else if (question) {
            moving_layer(next, ask_place(layer), layer.size, 0x123449, 0x75dfd7, 0x247d86);
        }
        interactive = layer.interactive && open;
        return true;
    }

    void update(const uint32_t* upper, const uint32_t* lower, const uint32_t* wide, int stride,
                const viewer_fitting_room::Tracker& t, const viewer_law::Assets& assets,
                const viewer_shop::IconMemory& icons, const uint8_t* ram) {
        hits.pieces.clear();
        messages.clear();
        interactive = holding_parent = preparing = entering = false;
        why = 1;
        language = assets.words.language;
        if (!ram || !upper || !lower || !t.active || !t.unit_menu || !t.unit.ok || !t.unit.roster ||
            t.step != viewer_fitting_room::Step::choose_unit || !assets.font.ok() || !assets.page_art.ok()) {
            reset();
            return;
        }
        // "Hire Unit", "View Equipment", "View Abilities" and "Turn Unit Away" take the places of the usual commands.
        // Its question comes from the first and the last of them, and none of them is Sort Units.
        const bool is_recruit = t.unit.is_recruit;
        has_buttons = !is_recruit;
        monument.read(viewer_shop::Ram{ram});
        auto page = read(viewer_shop::Ram{ram});
        messages.add(page.words_window);
        last_step(page);
        if (t.unit.record != unit_record) {
            // After a dismissal the next unit's page is up 14 pictures before the command list: the same page goes on.
            if (layered && menu_page && page.parked) {
                description.pixels.clear();
            } else {
                const int step = room_step;
                const int full = room_full;
                const int aside = side_step;
                const bool hand = manual && manual_away;
                reset();
                if (hand) {
                    manual = manual_away = true;
                    room_step = step;
                    room_full = full;
                    side_step = aside;
                } // another unit is under the hand
                else if (!is_recruit && !page.visible && !page.pre_entry) {
                    // Changing the selected record must not restart a slide between neighboring places.
                    side_step = aside;
                }
            }
            unit_record = t.unit.record;
        }
        const bool shown = visible || leaving;
        leaving = false;
        const bool idle = !page.visible && !page.pre_entry && roster_idle(viewer_shop::Ram{ram});
        if (!manual_away) {
            if (idle && !is_recruit && !sorting && viewer_fitting_room::x_tab_at_bottom(lower)) {
                follow_place(viewer_shop::Ram{ram}, assets);
            } else {
                leave_side();
            }
        }
        // A on Sort Units: the command list leaves with nothing to touch behind it (B has the roster's targets at
        // once).
        const bool to_sort = !is_recruit && page.closing && page.row == 3 && page.x > page.rest && visible &&
                             page_between_windows(viewer_shop::Ram{ram});
        if (to_sort) {
            sorting = true;
        }
        if (((page.parked && (page.row >= 3 || is_recruit)) || (page.pre_entry && layered) || to_sort) && wide &&
            t.fade >= 256) {
            const viewer_shop::Ram mem{ram};
            auto layer = read_layer(mem);
            messages.add(layer.window);
            layer.order = layer.kind == Layer::Kind::question && page.row == 3 &&
                          !is_recruit; // Dismiss Unit's asks in a box of its own
            if (layer.kind == Layer::Kind::sort) {
                if (manual_away) {
                    manual = manual_away = false;
                    quiet = true;
                }
                if (layer.interactive) {
                    manual = false;
                } else if (list_open && layer.row == Layer::rows - 1 && (mem.u32(held_buttons) & 1u)) {
                    manual = true;
                }
                list_open = layer.interactive;
            } else {
                list_open = false;
                manual |= layer.kind == Layer::Kind::none && sorting && !page.pre_entry && gap >= max_gap;
            }
            if (page.pre_entry) {
                quiet = manual = manual_away = false;
            }
            if (manual && layer.kind == Layer::Kind::none) {
                close_layer();
                manual_away = visible = true;
                why = 16;
                if (room_step) {
                    --room_step;
                }
                follow_place(mem, assets);
                interactive = b_tab_at_top(lower) && !room_drawn.grown;
                if (!draw_roster(canvas, hits, t, assets, icons, upper, lower, wide, stride, monument,
                                 dev_game_language::read(ram), Roster::manual, nullptr, room_drawn.side)) {
                    viewer_jobs::roster_scene(canvas, wide,
                                              stride); // a name that has no room: the units and Back alone
                    viewer_jobs_cards::back_pill(canvas, {&assets}, manual_pills(language).back);
                }
                return;
            }
            if (layer.kind == Layer::Kind::none) {
                ++gap;
            } else {
                gap = 0;
                max_gap = layer.kind == Layer::Kind::sort ? 10 : 30;
                layered = true;
                sorting |= layer.kind == Layer::Kind::sort; // also back from Manual Sort
                words_open = std::min(words_open, viewer_prompt::full - layer.size);
            }
            if (sorting) {
                step_room(!page.pre_entry);
            } else if (page.pre_entry) {
                words_open = std::min(words_open + viewer_prompt::step, viewer_prompt::full);
            }
            // SORT BY also comes back from Manual Sort, where the roster's page was up.
            const bool stays = layer.kind == Layer::Kind::none
                                   ? menu_page && gap <= max_gap && (page.pre_entry || page_between_windows(mem))
                                   : layer.kind != Layer::Kind::other;
            if (stays && under_layer(page, layer, upper, lower, wide, stride, t, assets, icons, ram)) {
                canvas.swap(next);
                visible = menu_page = true;
                why = 15;
                return;
            }
            hits.pieces.clear();
            interactive = false;
            close_layer();
            // A window this page does not know: the game's own picture, never the page held over it.
            if (page.parked && layer.kind == Layer::Kind::other) {
                leaving = visible = false;
                why = 2;
                return;
            }
        }
        manual = manual_away = quiet = false;
        holding_parent = entering = page.pre_entry;
        if (!page.visible && !page.pre_entry) {
            close_layer();
            if (room_step) {
                --room_step;
            }
            // The tracker already identified this roster while both screens
            // are dark. Waiting for the first lit frame leaves one unshifted
            // picture at the start of the fade (p71 slots frame 2054).
            preparing = t.fade == 0 && wide && stride >= 320;
            // Browsing the roster: no command list, no dialog owning input.
            if (!idle || !wide || stride < 256 + 64 || t.fade <= 0) {
                why = 2;
                visible = false;
                return;
            }
            const int level = std::min(256, t.fade);
            // The darkest fade-in frames (main PC, build 24, Dispatch roster 10651-10655 at 2-10 % brightness) cannot
            // be undone reliably: show the card area black there rather than switching to another layout for a few
            // frames.
            const auto dark = [&] {
                next.assign(viewer_clan::width * viewer_clan::height, 0);
                canvas.swap(next);
                hits.pieces.clear();
                visible = true;
                interactive = false;
                why = 4;
            };
            // The card needs the (X) Item List tab in place. When the tab slides out, the card
            // stays over the live roster until the next page is ready (story file 1, X at 2300:
            // the game's own picture, at another place, showed on 2307-2311).
            if (level >= 256 && shown && !is_recruit && !viewer_fitting_room::x_tab_at_bottom(lower)) {
                leaving = holding_parent = true;
                visible = false;
                why = 14;
                return;
            }
            bool drawn = false;
            const auto page_language = dev_game_language::read(ram);
            if (level >= 256) {
                drawn = draw_roster(next, hits, t, assets, icons, upper, lower, wide, stride, monument, page_language,
                                    is_recruit ? Roster::recruit : Roster::settled, &item_key, room_drawn.side);
            } else {
                unfade(upper, 256 * 192, level, faded_upper);
                unfade(lower, 256 * 192, level, faded_lower);
                unfade(wide, size_t(stride) * 192, level, faded_wide);
                const auto beyond =
                    viewer_jobs::floor_beyond; // the same for the floor around the frame, for this card only
                if (beyond.pixel) {
                    unfade(beyond.pixel, viewer_clan::width * viewer_clan::height, level, faded_floor);
                    viewer_jobs::floor_beyond.pixel = faded_floor.data();
                }
                drawn = draw_roster(next, hits, t, assets, icons, faded_upper.data(), faded_lower.data(),
                                    faded_wide.data(), stride, monument, page_language,
                                    is_recruit ? Roster::recruit : Roster::fading, &item_key, room_drawn.side);
                viewer_jobs::floor_beyond = beyond;
                if (drawn) {
                    apply_fade(next, level);
                }
            }
            if (drawn) {
                canvas.swap(next);
                visible = true;
                interactive = level >= 256;
                why = 5;
            } else if (level < max_dark_level) {
                why = 6;
                dark();
            } else {
                hits.pieces.clear();
                visible = false;
                why = 6;
            }
            return;
        }
        why = page.visible ? 11 : page.pre_entry ? 7 : 8;
        if (!page.visible) {
            visible = false;
            return;
        }
        // A closing menu can remain on the screen after its native controls
        // lose focus. Never let its old layout receive a click during this slide.
        // Another unit's page is drawn as the game draws it: its description goes and comes a picture or two later.
        if (page.closing && visible && !sorting && !page.passive_help && !page.changing_unit) {
            why = 10;
            return;
        }
        if (page.folding >= 0) {
            folded = true;
        } else if (page.description_ready || page.interactive) {
            folded = false;
        }
        const int words_size = folded ? std::min(words_open, std::max(page.folding, 0)) : words_open;
        Panel panel;
        if (description.ok()) {
            panel.help = description.box_at;
        }
        if (sorting) {
            step_room(false);
            panel.grown = panel_grown();
            panel.slide = page.closing ? 0 : slide_of(page.x, page.rest);
        } else if (layered) {
            words_open = std::min(words_open + viewer_prompt::step, viewer_prompt::full);
        }
        if (draw(next, hits, t, assets, icons, upper, lower, wide, stride, page, ram, monument,
                 page.interactive && !panel.slide, &item_key, layered ? &description : nullptr, words_size, panel)) {
            canvas.swap(next);
            visible = true;
            menu_page = true;
            gap = 0;
            menu_footer = panel.footer;
            if (page.description_ready && words_size == viewer_prompt::full && !sorting) {
                description.keep(canvas, panel.help);
                layered = false;
            }
            interactive = page.interactive;
            why = 11;
        } else {
            hits.pieces.clear();
            visible = false;
            why = 12;
        }
    }
};
} // namespace viewer_selected_unit
