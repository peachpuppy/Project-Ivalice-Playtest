#pragma once
// Equipment can hold a card under Optimize or while returning from its inventory.
// INV1 adds the hold count and outgoing layout (items or eligible jobs) before the unit and card.
// dev_video.cpp can append it to a wide picture and hand it back on the first window update.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace optimize_resume {

constexpr uint32_t inventory_tag = 0x31564e49u; // INV1
constexpr uint32_t tag = 0x3154504fu; // OPT1
constexpr std::size_t first_item = 5; // roster slot, unit number, name ID, job, level
using Identity = std::array<uint32_t, first_item + 5>;
constexpr std::size_t pixels = 384 * 216;
constexpr std::size_t card_words = Identity{}.size() + pixels;

struct Prompt {
    std::vector<uint32_t> words;
    uint32_t kind = tag;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    template <class Equipment>
    void remember(const Equipment& view, const uint8_t* ram, uint64_t frame) {
        if (frame && view.save_inventory(words, ram)) {
            kind = inventory_tag;
            shown = frame;
            return;
        }
        kind = tag;
        if (!frame || !view.can_save_optimize(ram)) {
            words.clear();
            shown = 0;
            return;
        }
        // The answer can change, but the card under it is fixed throughout the question.
        if (shown + 1 != frame || words.size() != card_words ||
            !std::equal(view.slot_owner.begin(), view.slot_owner.end(), words.begin())) {
            words = view.save_optimize(ram);
        }
        shown = words.empty() ? 0 : frame;
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        const auto count = card_words + (kind == inventory_tag ? 2 : 0);
        if (frame && shown == frame && !sides.empty() && words.size() == count) {
            sides.push_back(kind);
            sides.insert(sides.end(), words.begin(), words.end());
        }
    }

    std::size_t read(const void* data, std::size_t size, std::size_t edges, uint64_t frame) {
        *this = {};
        constexpr std::size_t bytes = card_words * sizeof(uint32_t);
        if (!data || !frame || !edges || size < edges || size - edges < sizeof(tag) + bytes) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag && marker != inventory_tag) return size;
        const auto count = card_words + (marker == inventory_tag ? 2 : 0);
        if (size - edges != sizeof(marker) + count * sizeof(uint32_t)) return size;
        kind = marker;
        words.resize(count);
        std::memcpy(words.data(), start + sizeof(marker), count * sizeof(uint32_t));
        loaded = frame;
        return edges;
    }

    template <class Equipment>
    bool restore(Equipment& view, const uint8_t* ram, uint64_t frame) {
        if (!loaded) {
            return false;
        }
        const bool first = frame >= loaded && frame - loaded <= 1;
        const bool restored = first && (kind == inventory_tag ? view.restore_inventory(words, ram, frame == loaded)
                                                               : view.restore_optimize(words, ram));
        *this = {};
        return restored;
    }
};

inline Prompt prompt;

} // namespace optimize_resume
