#pragma once
// What the open page remembers from earlier pictures and the game no longer has: the page under a message, a sum of
// money that the DS has covered, or which line of the Clan Menu was chosen. A saved state keeps it, so that the page is
// whole in the first picture after loading.
// Written by the page that is open (Clan Menu, Fitting Room, Dispatch, Unit Info), stored by dev_video_states.inc.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace page_resume {

// The numbers are in the saved states. A page whose words change their meaning gets a new number.
enum class Kind : uint32_t {
    none = 0,
    clan_ledger = 1,
    fitting_room = 2,
    dispatch_party = 3,
    unit_info = 4,
    floor = 5,
    cards = 6,
    item_list = 7,
    under_message = 8
};

using Words = std::vector<uint32_t>;

// A plain structure as words, for the same build of the structure.
template <class Value> constexpr size_t words_in = (sizeof(Value) + sizeof(uint32_t) - 1) / sizeof(uint32_t);

template <class Value> Words to_words(const Value& value) {
    static_assert(std::is_trivially_copyable_v<Value>);
    Words words(words_in<Value>);
    std::memcpy(words.data(), &value, sizeof(value));
    return words;
}

// `words` has at least words_in<Value>.
template <class Value> void from_words(const Words& words, Value& value) {
    static_assert(std::is_trivially_copyable_v<Value>);
    std::memcpy(static_cast<void*>(&value), words.data(), sizeof(value));
}

template <uint32_t tag> struct Record {
    static constexpr size_t closing_words = 3;  // after the page's own words: kind, their number, tag

    // Called in every picture in which the page would need this after a load.
    void remember(Kind page, uint64_t frame, Words page_words) {
        kind = page;
        words.swap(page_words);
        shown = frame;
        loaded = 0;
    }

    // Behind whatever is there already, so the last one written is the first to be read.
    void append(Words& scene, uint64_t frame) const {
        if (!frame || shown != frame || kind == Kind::none) {
            return;
        }
        scene.insert(scene.end(), words.begin(), words.end());
        scene.push_back(static_cast<uint32_t>(kind));
        scene.push_back(static_cast<uint32_t>(words.size()));
        scene.push_back(tag);
    }

    // Returns how many bytes belong to the parts before this one.
    size_t read(const void* data, size_t size, uint64_t frame) {
        *this = {};
        constexpr size_t word = sizeof(uint32_t);
        if (!data || !frame || size % word != 0 || size < closing_words * word) {
            return size;
        }
        const auto* bytes = static_cast<const unsigned char*>(data);
        uint32_t closing[closing_words];
        std::memcpy(closing, bytes + size - sizeof(closing), sizeof(closing));
        const size_t count = closing[1];
        if (closing[2] != tag || count > size / word - closing_words) {
            return size;
        }
        const size_t before = size - (count + closing_words) * word;
        words.resize(count);
        if (count) {
            std::memcpy(words.data(), bytes + before, count * word);
        }
        kind = static_cast<Kind>(closing[0]);
        loaded = frame;
        return before;
    }

    // Does the picture belong to a state that was saved on this page? Only until the page takes what it had.
    bool is_of(Kind page, uint64_t frame) const {
        return loaded && page == kind && frame >= loaded && frame - loaded <= 1;
    }

    // What the page had when the state was saved, once; empty if there is nothing. A running game shows the saved
    // picture again, a new one starts with the picture after it.
    Words take(Kind page, uint64_t frame) {
        if (!loaded || page != kind) {
            return {};
        }
        Words result;
        if (is_of(page, frame)) {
            result.swap(words);
        }
        *this = {};
        return result;
    }

private:
    Kind kind = Kind::none;
    Words words;
    uint64_t shown = 0;
    uint64_t loaded = 0;
};

inline Record<0x314d4750> record; // PGM1
inline Record<0x314d5449> item_list; // ITM1: what a hint covers in the Item List (dev_item_cards.hpp)
inline Record<0x31474d55> under_message; // UMG1: the list that a message covers (dev_page_under_message.hpp)
inline Record<0x31524c46> floor;  // FLR1: the roster's floor beyond the 16:9 frame (dev_roster_floor.hpp)
inline Record<0x31445243> cards;  // CRD1: how far the game's displays were moved (dev_geometry_resume.hpp)

} // namespace page_resume
