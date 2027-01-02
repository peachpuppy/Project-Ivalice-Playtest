#pragma once
#include "dev_message_text.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

// The title's one-use Quick Save warning. Read only the supported game's
// dialog, never the save. The original code owns the answer and its effects.
namespace viewer_quick_save {
using Canvas = std::vector<uint32_t>;
using Ink = uint32_t;
using viewer_clan::band;
using viewer_clan::rounded;

struct Dialog {
    uint32_t node = 0;
    uint32_t scale = 0;
    bool cancel = true;
    bool interactive = false;
    bool closing = false;
    viewer_clan::Rect box{}; // on the DS; its size follows the words
};

// The warning in the game's text, in every language.
constexpr int message_group = 52;
constexpr int message_number = 112;

// The DS row of an answer: the last two lines of the box, with four rows below them.
inline int answer_row(const viewer_clan::Rect& box, int answer) {
    return box.y + box.h - 36 + 16 * answer;
}

inline Dialog read(viewer_shop::Ram r, uint32_t previous) {
    constexpr uint32_t manager_slot = 0x021299ec;
    constexpr uint32_t active_slot = 0x021299f0;
    constexpr uint32_t targets = 0x021312dc;
    const auto manager = r.u32(manager_slot);
    if ((manager & 3) || !r.ok(manager, 4)) {
        return {};
    }
    const auto n = r.u32(manager);
    if ((n & 3) || !r.ok(n, 0x358) || r.u32(n) || r.u32(n + 4) || r.u32(n + 0x274) != n) {
        return {};
    }
    // A generic two-answer box is insufficient. Check the number of answers, the
    // title-specific touch table, live owner and the text together.
    const viewer_clan::Rect box{r.u16(n + 0x10), r.u16(n + 0x12), r.u16(n + 0x14), r.u16(n + 0x16)};
    if (box.y != 32 || box.h < 52 || box.x + box.w > 256 || box.y + box.h > 192 || r.u16(n + 0x318) != 0x102) {
        return {};
    }
    for (uint32_t row = 0; row < 2; ++row) {
        const uint32_t target = targets + 20 * row;
        const uint32_t top = static_cast<uint32_t>(answer_row(box, static_cast<int>(row)));
        if (r.u32(target) != static_cast<uint32_t>(box.x + 8) || r.u32(target + 4) != top ||
            r.u32(target + 8) != static_cast<uint32_t>(box.x + box.w - 8) || r.u32(target + 12) != top + 16 ||
            r.u32(target + 16) != 1) {
            return {};
        }
    }
    const auto mode = r.u32(n + 0x270);
    const auto phase = r.u32(n + 0x1a0);
    const auto scale = r.u32(n + 0x1a8);
    const auto owner = r.u32(active_slot);
    const auto table = r.u32(n + 0x19c);
    const bool opening = mode == 0x26;
    const bool closing = mode == 0x76;
    if ((!opening && !closing && mode != 0x36) || (owner != n && !(opening && !owner)) || phase < 1 || phase > 3 ||
        scale > 4096 || (phase == 3 && !closing)) {
        return {};
    }
    // The game drops its touch table before the shrinking animation ends.
    if (table != targets && !(closing && !table && previous == n)) {
        return {};
    }
    // Once known, it stays known: its lines may go before the box has shrunk.
    if (previous != n && !viewer_message::shows_every_line(r, n, message_group, message_number)) {
        return {};
    }
    const auto answer = r.u16(n + 0x31a);
    if (!opening && answer > 1) {
        return {};
    }
    // The uninitialised opening cursor is zero, but Cancel is the default.
    return {
        n,       scale, opening || answer == 1, mode == 0x36 && phase == 2 && scale == 4096 && r.u32(n + 0x288) == 7,
        closing, box};
}

// The words of the warning as the game has them, line by line.
struct Words {
    std::vector<std::string> lines;
    std::vector<std::string> answers;

    bool is_complete() const { return lines.size() >= 2 && answers.size() == 2; }
};

inline Words read_words(viewer_shop::Ram ram, uint32_t charset) {
    constexpr uint8_t new_line = 0xc0;
    constexpr uint8_t last_answer = 0xc8;
    constexpr uint8_t first_answer = 0xc7;
    Words words;
    const uint32_t data = viewer_message::group_data(ram, message_group);
    if (!data || !charset || message_number >= ram.u16(data)) {
        return words;
    }
    const uint32_t entry = data + 2 + 10u * static_cast<uint32_t>(message_number);
    const uint32_t length = ram.u32(entry);
    const uint32_t message = data + ram.u32(entry + 4);
    if (length > 1024 || !ram.ok(message, length)) {
        return words;
    }

    std::string text;
    bool is_answer = false;
    for (uint32_t i = 0; i < length; ++i) {
        const uint8_t code = ram.u8(message + i);
        if (code && code < new_line) {
            text += viewer_shop::charset_char(ram, charset, code);
            continue;
        }
        if (!text.empty()) {
            (is_answer ? words.answers : words.lines).push_back(text);
        }
        text.clear();
        if (code == first_answer || code == last_answer) {
            is_answer = true;
        }
        ++i; // a control code has one byte more
    }
    return words;
}

inline void map_answers(viewer_clan::Layout& hits, bool interactive, const viewer_clan::Rect& box) {
    hits.pieces.clear();
    if (!interactive) {
        return;
    }
    // Tile each wider row back into the safe interior of its own DS target.
    for (int i = 0; i < 2; ++i) {
        for (int x : {40, 192}) {
            const int y = 142 + 18 * i;
            const int source = answer_row(box, i);
            hits.map({48, source + 1, 152, 1}, x, y);
            hits.map({48, source, 152, 16}, x, y + 1);
            hits.map({48, source + 14, 152, 1}, x, y + 17);
        }
    }
}

inline void gem(Canvas& c, int x, int y, int radius, Ink color) {
    for (int i = -radius; i <= radius; ++i) {
        int half = radius - std::abs(i);
        band(c, x - half, y + i, 2 * half + 1, 1, color);
    }
}

inline void backdrop(Canvas& c) {
    constexpr int width = viewer_clan::width;
    constexpr int height = viewer_clan::height;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int delta = (std::abs(y - 108) * 2 + std::abs(x - 192)) / 22;
            int u = std::abs(x % 32 - 16);
            int v = std::abs(y % 24 - 12);
            int l = (u * 3 + v * 4 <= 44 ? 3 : 0) - delta;
            c[y * width + x] = (uint32_t(83 + l * 2) << 16) | (uint32_t(48 + l) << 8) | uint32_t(38 + l);
        }
    }
}

inline void cursor(Canvas& c, int x, int y, bool on) {
    rounded(c, x, y, 7, 7, 2, on ? 0xd95516 : 0x4b201b);
    rounded(c, x + 1, y + 1, 5, 5, 1, on ? 0xff9325 : 0x77332a);
    if (on) {
        rounded(c, x + 2, y + 2, 3, 3, 1, 0xfffa9c);
        band(c, x + 3, y + 3, 1, 1, 0xffffff);
    }
}

// The warning's own words in brown, a line across the card, and what matters most below it in red.
inline void warning(Canvas& c, const viewer_clan::DrawData& data, const Words& words, bool cancel) {
    c.resize(viewer_clan::width * viewer_clan::height);
    auto text = [&](int x, int y, const char* str, Ink ink = 0x563323, Ink outline = 0xe8cc90, Ink shadow = 0xc69760) {
        viewer_clan::label(c, data, x, y, str, outline, shadow, ink);
    };
    backdrop(c);
    constexpr int left = 23;
    constexpr int top = 26;
    constexpr int w = 338;
    constexpr int h = 163;
    rounded(c, left, top + 3, w, h, 7, 0x331b18);
    viewer_clan::card(c, left, top, w, h);
    rounded(c, left + 4, top + 4, w - 8, 24, 5, 0x813e2c);
    band(c, left + 9, top + 26, w - 18, 1, 0xb77b48);
    text(41, 33, data.word(viewer_words::quick_save), 0xffedc8, 0x50201b, 0x984932);
    for (int k = 0; k < 3; k++) {
        gem(c, 330 + 7 * k, 41, k == 1 ? 3 : 2, k == 1 ? 0xf5c779 : 0xb47746);
    }
    const auto rule = [&](int y) {
        band(c, 41, y, 302, 1, 0xc0965d);
        band(c, 41, y + 1, 302, 1, 0xf3db9e);
    };
    constexpr Ink red = 0x813422;
    if (!words.is_complete()) {
        text(41, 59, "The Quick Save data will be deleted after it is loaded.");
        text(41, 76, "If you turn the power OFF, you will not be able to continue");
        text(41, 93, "from the Quick Save data.");
        rule(113);
        text(41, 117, "Are you sure you want to load the Quick Save data?", red);
    } else {
        // French and Spanish have no question at the end. Their last two lines are one sentence: it goes below.
        const int count = static_cast<int>(words.lines.size());
        const int above = count - 2;
        const int first_row = above == 1 ? 67 : 59;
        for (int i = 0; i < above; ++i) {
            text(41, first_row + 17 * i, words.lines[static_cast<size_t>(i)].c_str());
        }
        rule(96);
        for (int i = 0; i < 2; ++i) {
            text(41, 100 + 17 * i, words.lines[static_cast<size_t>(above + i)].c_str(), red);
        }
    }
    rounded(c, 35, 139, 314, 43, 5, 0xc3955d);
    rounded(c, 36, 140, 312, 41, 4, 0x8e402e);
    for (int i = 0; i < 2; i++) {
        bool on = (i == int(cancel));
        int y = 142 + 18 * i;
        if (on) {
            rounded(c, 40, y, 304, 18, 3, 0x713023);
        }
        cursor(c, 48, y + 6, on);
        const char* answer = i ? "Cancel" : "Continue";
        if (words.is_complete()) {
            answer = words.answers[static_cast<size_t>(i)].c_str();
        }
        text(61, y, answer, on ? 0xffdd73 : 0xffedd0, on ? 0x77310f : 0x542018, on ? 0xe65b19 : 0x9e5036);
    }
}

struct State {
    Dialog last{};
    Words words; // empty in English: the card has its own line breaks there
    uint64_t frame = 0;
};

inline bool compose(State& state, viewer_shop::Ram ram, uint64_t frame, const viewer_clan::DrawData& data,
                    Canvas& canvas, viewer_clan::Layout& hits) {
    if (frame < state.frame || frame - state.frame > 2) {
        state = {};
    }
    const auto old = state.last;
    auto dialog = read(ram, old.node);
    if (dialog.node && dialog.node != old.node && data.language() != dev_game_language::Language::english) {
        state.words = read_words(ram, data.assets->words.charset);
        if (!state.words.is_complete()) {
            dialog = {}; // not readable: the game's own box stays
        }
    }
    state.last = dialog;
    state.frame = frame;
    if (!dialog.node) {
        // One last sliver reaches the display while the dialog is retiring.
        // The list head can still be populated. Bound the cover by the last
        // verified closing scale and time instead of waiting for an empty list.
        if (!old.closing || old.scale > 0x400) {
            return false;
        }
        canvas.assign(viewer_clan::width * viewer_clan::height, 0);
        hits.pieces.clear();
        return true;
    }
    if (old.node != dialog.node || old.cancel != dialog.cancel || old.scale != 4096 || dialog.scale != 4096 ||
        old.interactive != dialog.interactive) {
        warning(canvas, data, state.words, dialog.cancel);
        map_answers(hits, dialog.interactive, dialog.box);
        // Match the game's open/close timing without resizing the lettering.
        if (dialog.scale < 4096) {
            for (auto& p : canvas) {
                const auto light = [&](uint32_t v) { return ((v & 255) * dialog.scale) >> 12; };
                p = (light(p >> 16) << 16) | (light(p >> 8) << 8) | light(p);
            }
        }
    }
    return true;
}
} // namespace viewer_quick_save
