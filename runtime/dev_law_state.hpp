#pragma once
// The battle's objective, law and privilege, read from the game's memory. Read-only.
//
//   0x021264BC (u32)  the current battle's script text group; entry 0 is the objective ("Defeat Klesta!"). The same
//                     value stands at 0x0212EF3C and 0x0212EF4C.
//   0x0212D9A6 (u8)   the Forbidden law, an index into the game's Forbidden list of 72
//   0x0212D9A5 (u8)   the Privilege, an index into the Privilege list of 65; 0 = none
//
// Checked on six memory pictures of three battles (intro fight, Galerria Deep, Nazan Mines;
// docs/DEV_LOG_SINGLE_SCREEN_20261126.md). The game loads the two lists only to draw the upper screen and then frees
// them, so the names come from the player's asset file (dev_widescreen_assets.hpp).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#include "dev_game_language.hpp"
#include "dev_law_text.hpp"
#include "dev_widescreen_assets.hpp"
#include "dev_window_shop.hpp"

namespace viewer_law {

constexpr uint32_t objective_group_pointer = 0x021264BCu;
constexpr uint32_t forbidden_law_address = 0x0212D9A6u;
constexpr uint32_t privilege_address = 0x0212D9A5u;
constexpr int text_cap = 64; // "Defeat all foes while defending the sky pirates!" has 48 letters
constexpr int label_cap = 24;

struct State {
    bool ok = false;
    int forbidden = 0;
    int privilege = 0;
    char objective[text_cap]{};
    char law[text_cap]{};
    char grant[text_cap]{};
    char law_label[label_cap] = "FORBIDDEN";
    char grant_label[label_cap] = "PRIVILEGE";
    uint64_t key = 0;
};

inline bool is_text_group(const Ram& ram, uint32_t group) {
    if (!group || (group & 1u) || !ram.ok(group, 12)) {
        return false;
    }
    const unsigned count = ram.u16(group);
    return count >= 1 && count <= 4000 && ram.u32(group + 6) == 2u + 10u * count && ram.ok(group, 2u + 10u * count);
}

// The objective as the script text of the battle has it, in the game's bytes.
struct ObjectiveText {
    const uint8_t* bytes = nullptr; // null: not in memory now
    uint32_t length = 0;
};

inline ObjectiveText find_objective(const Ram& ram) {
    constexpr uint32_t max_length = 256;
    const uint32_t group = ram.u32(objective_group_pointer);
    if (!is_text_group(ram, group)) {
        return {};
    }
    const uint32_t length = ram.u32(group + 2);
    const uint32_t offset = ram.u32(group + 6);
    if (!length || length > max_length || !ram.ok(group + offset, length)) {
        return {};
    }
    return {ram.at(group + offset), length};
}

inline void decode_name(const Ram& ram, uint32_t charset, const std::string& name, char (&out)[text_cap]) {
    decode(ram, charset, reinterpret_cast<const uint8_t*>(name.data()), name.size(), out, text_cap);
}

// The names of the law and of the privilege and the header's two words, in the game's language.
inline void read_names(const Ram& ram, uint32_t charset, const Assets& assets, State& state) {
    const Translation* translated = assets.translation(dev_game_language::read(ram.p));
    if (translated && !translated->laws_ok()) {
        translated = nullptr; // an older file: everything English
    }
    if (translated) {
        std::snprintf(state.law_label, sizeof state.law_label, "%s", translated->labels[0].c_str());
        std::snprintf(state.grant_label, sizeof state.grant_label, "%s", translated->labels[1].c_str());
    }
    const auto& laws = translated ? translated->forbidden : assets.forbidden;
    decode_name(ram, charset, laws[static_cast<size_t>(state.forbidden)], state.law);
    if (state.privilege) {
        const auto& privileges = translated ? translated->privilege : assets.privilege;
        decode_name(ram, charset, privileges[static_cast<size_t>(state.privilege)], state.grant);
    }
}

// Another number for another card.
inline uint64_t key_of(const State& state) {
    uint64_t hash = 1469598103934665603ull;
    for (const char* text : {state.objective, state.law, state.grant}) {
        for (; *text; ++text) {
            hash ^= static_cast<uint8_t>(*text);
            hash *= 1099511628211ull;
        }
    }
    return hash ^ static_cast<uint64_t>(state.forbidden) << 8 ^ static_cast<uint64_t>(state.privilege) << 16;
}

// `seen`: the objective read from the DS upper screen (ScreenLine). It wins as soon as there is one: the text's place
// in memory is used again during a battle and could hold another text that looks just as valid. Memory only before
// that.
inline State read(const Ram& ram, uint32_t charset, const Assets& assets, const std::string& seen = {}) {
    State state;
    if (!ram.p || !assets.ok()) {
        return state;
    }
    const ObjectiveText objective = seen.empty() ? find_objective(ram) : ObjectiveText{};
    if (!objective.bytes && seen.empty()) {
        return state;
    }
    state.forbidden = ram.u8(forbidden_law_address);
    state.privilege = ram.u8(privilege_address);
    if (state.forbidden >= forbidden_count || state.privilege >= privilege_count) {
        return state;
    }
    if (objective.bytes) {
        decode(ram, charset, objective.bytes, objective.length, state.objective, text_cap);
    } else {
        std::snprintf(state.objective, sizeof state.objective, "%s", seen.c_str());
    }
    read_names(ram, charset, assets, state);
    state.key = key_of(state);
    state.ok = state.objective[0] != 0;
    return state;
}

} // namespace viewer_law
