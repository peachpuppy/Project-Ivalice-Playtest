#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace sort_resume {

// The question covers the original list. Keep one copy for this prompt alone, so the
// window need not copy a whole screen on every frame while waiting for an answer.
constexpr uint32_t tag = 0x31545253; // SRT1
constexpr size_t list_words = 1 + 256 * 192; // selected item, then the list

struct Prompt {
    std::vector<uint32_t> list;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    template<class Items>
    void remember(const Items& items, const uint8_t* ram, uint64_t frame) {
        if (!items.visible || !items.has_whole_list || items.page != decltype(items.page)::sort) {
            list.clear();
            shown = 0;
            return;
        }
        if (shown + 1 != frame || list.empty() || list.front() != static_cast<uint32_t>(items.pictured_item)) {
            list = items.save_sort_list(ram);
        }
        shown = list.empty() ? 0 : frame;
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (!sides.empty() && shown == frame && list.size() == list_words) {
            sides.push_back(tag);
            sides.insert(sides.end(), list.begin(), list.end());
        }
    }

    size_t read(const void* data, size_t size, size_t edges, uint64_t frame) {
        *this = {};
        constexpr size_t bytes = list_words * sizeof(uint32_t);
        if (!data || !edges || size != edges + sizeof(tag) + bytes) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag) {
            return size;
        }
        list.resize(list_words);
        std::memcpy(list.data(), start + sizeof(marker), bytes);
        loaded = frame;
        return edges;
    }

    template<class Items>
    void restore(Items& items, const uint8_t* ram, const uint32_t* upper, uint64_t frame) {
        if (!loaded) {
            return;
        }
        if (frame >= loaded && frame - loaded <= 1) {
            items.restore_sort_list(list, ram, upper);
        }
        *this = {};
    }
};

inline Prompt prompt;

} // namespace sort_resume
