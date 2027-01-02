#pragma once
// The keys of the clan page (dev_window_clan_page.hpp): who gets L3 / J, and which buttons the open page keeps.
#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_clan_page {

// The card that L3 / J belongs to. In a battle it is always the law card, on the maps the clan page. Nowhere else does
// the key turn a switch that nobody sees.
enum class Key { none, law, clan };

inline Key key_target(bool battle_page, bool clan_shown) {
    return battle_page ? Key::law : clan_shown ? Key::clan : Key::none;
}

// The open page is the top layer: B closes it, and no button reaches the game under it. A button that was held
// meanwhile stays with the page until it has been released once, the B that closed it and a direction alike. The soft
// reset (L, R, Start and Select) always passes.
struct KeyGuard {
    static constexpr uint32_t button_b = 2;
    static constexpr uint32_t soft_reset = 0x30c;
    uint32_t held = 0;
    uint32_t kept = 0; // from the game

    // Returns the buttons that the game gets. Ask State::blocks() for the picture on screen, so a page that is not
    // drawn, for any reason, blocks nothing.
    uint32_t pass(uint32_t buttons, bool blocks, bool& close) {
        const uint32_t pressed = buttons & ~held;
        held = buttons;
        kept &= buttons;
        close = false;
        if ((buttons & soft_reset) == soft_reset) {
            kept = 0;
            return buttons;
        }
        if (!blocks) {
            return buttons & ~kept;
        }
        close = (pressed & button_b) != 0;
        kept |= buttons;
        return 0;
    }
};

// For tests only (IVALICE_DEV_CARD_KEYS=frame,frame,...): J in exactly those pictures of the game, so that two runs
// can be compared picture by picture.
struct KeyFrames {
    std::vector<uint64_t> at;

    explicit KeyFrames(const char* text) {
        const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
        uint64_t number = 0;
        for (; text && *text; ++text) {
            if (!is_digit(*text)) {
                continue;
            }
            number = number * 10 + static_cast<uint64_t>(*text - '0');
            if (!is_digit(text[1])) {
                at.push_back(number);
                number = 0;
            }
        }
    }

    bool has(uint64_t frame) const { return std::find(at.begin(), at.end(), frame) != at.end(); }
};

} // namespace viewer_clan_page
