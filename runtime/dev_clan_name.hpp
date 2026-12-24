#pragma once
// The clan's name in the texts of quests and notices.
//
// The player chooses the name, so the game's text files only hold a mark where it belongs ("Clan <name>, a request.").
// tools/make_clan_quest_catalog.py keeps that mark in our catalogue, and the name goes in here when a text is shown.
// The name comes from the game's memory, in the game's own letters. It is the same place in all three languages.
#include "dev_guest_ram.hpp"
#include <cstddef>
#include <cstdint>
#include <string>

namespace dev_clan_name {
// The hero's name follows in the same kind of field (hero_name_addr in dev_window_fitting.hpp). The page on which the
// player writes the name has nine places.
constexpr uint32_t name_address = 0x0212b0b8;
constexpr uint32_t name_bytes = 20; // with the 0 at its end

constexpr char mark = '\xfe';       // CLAN_NAME in the catalogue tool; the game has no such letter
constexpr uint8_t last_letter = 191; // higher numbers are instructions, not letters

// Empty while no saved game is loaded.
inline std::string read(viewer_shop::Ram ram) {
    std::string name;
    for (uint32_t i = 0; i < name_bytes; ++i) {
        const uint8_t letter = ram.u8(name_address + i);
        if (letter == 0) return name;
        if (letter > last_letter) break;
        name.push_back(static_cast<char>(letter));
    }
    return {}; // no end, or no letter: this is not a name
}

struct Text {
    std::string words;
    bool is_whole = true; // false: it ends early, because the name is not known
};

// The text with the name in it. Without a name it ends before the first mark: better a short text than a wrong one.
inline Text put_into(const std::string& text, const std::string& name) {
    Text result;
    for (const char letter : text) {
        if (letter != mark) {
            result.words.push_back(letter);
        } else if (name.empty()) {
            result.is_whole = false;
            break;
        } else {
            result.words += name;
        }
    }
    return result;
}
} // namespace dev_clan_name
