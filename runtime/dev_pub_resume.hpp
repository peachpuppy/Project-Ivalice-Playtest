#pragma once
// What a saved state needs in addition while the game's Gil bar covers the B button of a Pub page: the button as it was
// last seen whole (dev_pub_back_button.hpp). It is saved behind the edges of the wide picture (dev_video_resume.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pub_resume {

constexpr uint32_t tag = 0x31425550; // PUB1
constexpr std::size_t button_rows = 19;
constexpr std::size_t button_columns = 32; // to the screen's edge

struct Button {
    std::array<uint32_t, button_rows> reach{}; // how many columns each row has, counted from the screen's edge
    std::array<uint32_t, button_rows * button_columns> pixels{}; // column 0 is the one at the edge
};

struct CoveredButton {
    Button button;
    uint64_t shown = 0; // the last picture on which the bar covered it
    bool is_loaded = false;

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (!frame || shown != frame || sides.empty()) {
            return;
        }
        sides.push_back(tag);
        sides.insert(sides.end(), button.reach.begin(), button.reach.end());
        sides.insert(sides.end(), button.pixels.begin(), button.pixels.end());
    }

    // Returns the bytes left for the parts of other pages.
    std::size_t read(const void* data, std::size_t size, std::size_t edges) {
        *this = {};
        if (!data || !edges || size != edges + sizeof(tag) + sizeof(Button)) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag) {
            return size;
        }
        std::memcpy(&button, start + sizeof(marker), sizeof(button));
        is_loaded = true;
        return edges;
    }
};

inline CoveredButton covered_button;

} // namespace pub_resume
