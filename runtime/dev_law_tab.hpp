#pragma once
// The law as a narrow tab beside the game's list of privileges. Before a battle the game's "Select a clan privilege."
// list stands in the middle of the 16:9 field and the Judge card (222 DS pixels) does not fit beside it (about 88 free
// on the right). So the same objective and Forbidden law are stacked anew: the card's rows, colours, font, marks,
// corners and soft edge, the text wrapped at spaces (a long objective such as "Defeat the Lord of the Flowsand!" takes
// two lines). No Judge and no privilege row (it is being chosen). The paper grows with the law: up to three lines in
// English ("Targeting Adjacent Units"), four in Spanish.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dev_law_drawing.hpp"
#include "dev_law_state.hpp"
#include "dev_widescreen_assets.hpp"

namespace viewer_law {

constexpr int tab_w = 100;
constexpr int tab_max_law_lines = 4;
constexpr int tab_objective_x = 28;
constexpr int tab_max_objective_lines = 4;
constexpr int tab_line_rows = 16;
constexpr int tab_text_margin = 3;   // free columns between a line of text and the tab's right edge
constexpr int tab_mark_to_text = 18; // from the left edge of the cross to the law's first letter

// Greedy wrap into at most `lines` lines of at most `width` px, at spaces and after a hyphen ("non-elemental"); the
// last line keeps the rest (card_text cuts it at the edge). Always at least one line.
inline std::vector<std::string> wrap_text(const Font& font, const char* text, int width, int lines) {
    std::vector<std::string> wrapped(1);
    bool needs_space = false;
    for (const char* at = text; at && *at;) {
        const char* end = at;
        while (*end && *end != ' ' && *end != '-') {
            ++end;
        }
        if (*end == '-') {
            ++end;
        }
        const std::string word(at, end);
        std::string& line = wrapped.back();
        const std::string joined = needs_space ? line + " " + word : line + word;
        const bool is_last_line = static_cast<int>(wrapped.size()) >= lines;
        if (line.empty() || is_last_line || card_text_width(font, joined.c_str()) <= width) {
            line = joined;
        } else {
            wrapped.push_back(word);
        }
        needs_space = *end == ' ';
        at = needs_space ? end + 1 : end;
    }
    return wrapped;
}

struct TabRows {
    std::vector<std::string> goal;
    std::vector<std::string> law;
    int law_x = card_text_x;
    int bar = 0;
    int strip = 0;
    int paper = 0;
    int rule = 0;
    int height = 0;
};

// A single word can be wider than the column under FORBIDDEN ("Rapprochements", "convencionales"). The law and its
// cross then begin further left, where the paper is empty.
inline int tab_law_x(const Font& font, const std::vector<std::string>& law, int tab_width) {
    int widest = 0;
    for (const std::string& line : law) {
        widest = std::max(widest, card_text_width(font, line.c_str()));
    }
    const int farthest_left = tab_mark_to_text + tab_text_margin;
    return std::clamp(tab_width - tab_text_margin - widest, farthest_left, card_text_x);
}

inline TabRows tab_rows(const State& state, const Assets& assets, int width = tab_w) {
    TabRows rows;
    rows.goal =
        wrap_text(assets.font, state.objective, width - tab_text_margin - tab_objective_x, tab_max_objective_lines);
    rows.law = wrap_text(assets.font, state.law, width - tab_text_margin - card_text_x, tab_max_law_lines);
    rows.law_x = tab_law_x(assets.font, rows.law, width);
    rows.bar = tab_line_rows * static_cast<int>(rows.goal.size());
    rows.strip = rows.bar + 2;
    rows.paper = rows.strip + strip_rows;
    rows.rule = rows.paper + tab_line_rows * static_cast<int>(rows.law.size());
    rows.height = rows.rule + 2;
    return rows;
}

inline int tab_height(const State& state, const Assets& assets) {
    return assets.font.ok() ? tab_rows(state, assets).height : 0;
}

inline void render_tab(const State& state, const Assets& assets, uint32_t* pixels, int width, int height) {
    const Font& font = assets.font;
    if (!pixels || width <= 0 || height <= 0 || !font.ok()) {
        return;
    }
    const Painter painter{pixels, width, height};
    const TabRows rows = tab_rows(state, assets, width);
    draw_rows(painter, [&](int y) {
        return y < rows.bar     ? bar_colour
               : y < rows.strip ? bar_edge_colour
               : y < rows.paper ? strip_colour
               : y < rows.rule  ? paper_colour
                                : rule_colour;
    });
    draw_exclamation_tab(painter, rows.bar);
    draw_card_edge(painter);

    const int text_right = width - tab_text_margin;
    for (size_t i = 0; i < rows.goal.size(); ++i) {
        const int y = tab_line_rows * static_cast<int>(i);
        card_text(painter, font, tab_objective_x, y, rows.goal[i].c_str(), ink_objective, text_right);
    }
    draw_row_label(painter, rows.strip, state.law_label, forbidden_label_colour, x_mark, rows.law_x - tab_mark_to_text);
    for (size_t i = 0; i < rows.law.size(); ++i) {
        const int y = rows.paper + tab_line_rows * static_cast<int>(i);
        card_text(painter, font, rows.law_x, y, rows.law[i].c_str(), ink_law, text_right);
    }
}

} // namespace viewer_law
