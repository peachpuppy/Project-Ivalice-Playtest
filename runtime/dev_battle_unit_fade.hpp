#pragma once
// How the pages of a battle's Unit Info follow one another. They dissolve as the map's pages do (Presenter in
// dev_unit_info_view.hpp): over the same number of pictures, and with empty panels in the middle where the words of two
// pages would mix. The map's pages contain their scene. These lie over the live field, so a pixel that only one of the
// two pages has comes or goes by its opacity. Start reading at PageFade::step().
#include "dev_battle_unit_cards.hpp"
#include "dev_unit_info_view.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace viewer_battle_unit {

constexpr int solid = 255;              // the opacity of a canvas that hides what is under it

inline Canvas empty_canvas() {
    return Canvas(static_cast<size_t>(viewer_unit_info::width) * viewer_unit_info::height, clear);
}

// What the window draws over the field, one canvas after the other. No two of them have a pixel in the same place.
struct Layer {
    Canvas pixels;
    int opacity = solid;
};

// `part` of `whole` of the way from one colour to the other.
inline uint32_t mix(uint32_t from, uint32_t to, int part, int whole) {
    uint32_t mixed = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int start = static_cast<int>((from >> shift) & 255u);
        const int end = static_cast<int>((to >> shift) & 255u);
        mixed |= static_cast<uint32_t>(start + (end - start) * part / whole) << shift;
    }
    return mixed;
}

class PageFade {
public:
    enum class Kind {
        together,             // both pages dissolve into each other, or a page into the field
        through_empty_panels, // first the old words go, then the new ones come
        through_blue,         // the same with plain blue, for pages that are full of words
    };

    // The page that shall stand there from now on. An empty number: none, the field alone. The same number again
    // changes the page at once, as a new row in a list does.
    void show(uint64_t number, const Canvas& page, Kind kind = Kind::together) {
        next = {number, page, kind};
    }

    void leave() { show(0, empty_canvas()); }

    // The page stands there whole, without a way in.
    void show_at_once(uint64_t number, const Canvas& page) {
        forget();
        shown = next = {number, page, Kind::together};
    }

    void forget() { *this = {}; }

    bool is_visible() const { return shown.number != 0 || left > 0; }
    bool is_moving() const { return left > 0; }
    uint64_t number() const { return shown.number; }

    // One picture of the game. A change that comes while another is on its way waits for its end, so nothing jumps.
    void step() {
        if (left > 0) {
            --left;
        }
        if (next.number == shown.number) {
            shown.page = next.page;
        } else if (left == 0) {
            before = std::move(shown.page);
            if (before.empty()) {
                before = empty_canvas();
            }
            shown = next;
            left = pictures;
        }
        compose();
    }

    const std::array<Layer, 3>& layers() const { return drawn; }

private:
    static constexpr int pictures = viewer_unit_info::Presenter::fade_frames;

    struct Page {
        uint64_t number = 0;
        Canvas page;
        Kind kind = Kind::together;
    };

    Page shown, next;
    Canvas before; // the page that goes
    int left = 0;  // pictures until the new page stands alone
    std::array<Layer, 3> drawn;
    viewer_unit_info::EmptyPanels empty_panels;

    void compose() {
        if (left == 0) {
            drawn[0] = {shown.page, solid};
            drawn[1].pixels.clear();
            drawn[2].pixels.clear();
            return;
        }
        if (shown.kind == Kind::together) {
            dissolve(before, shown.page, pictures + 1 - left, pictures + 1);
            return;
        }
        constexpr int half = pictures / 2;
        const Canvas panels =
            shown.kind == Kind::through_blue ? blue_panels(shown.page) : empty_panels.draw(shown.page, empty_canvas());
        if (left > half) {
            dissolve(before, panels, half + 1 - (left - half), half + 1);
        } else {
            dissolve(panels, shown.page, half + 1 - left, half + 1);
        }
    }

    static Canvas blue_panels(Canvas page) {
        constexpr uint32_t blue = 0x003051; // as between the map's pages
        for (uint32_t& pixel : page) {
            pixel = pixel == clear ? clear : blue;
        }
        return page;
    }

    // Splits both pages into what they share, which is mixed, and what only one of them has.
    void dissolve(const Canvas& from, const Canvas& to, int part, int whole) {
        auto& [shared, going, coming] = drawn;
        shared = {empty_canvas(), solid};
        going = {empty_canvas(), solid * (whole - part) / whole};
        coming = {empty_canvas(), solid * part / whole};
        for (size_t i = 0; i < to.size(); ++i) {
            const bool was_there = from[i] != clear;
            const bool will_be_there = to[i] != clear;
            if (was_there && will_be_there) {
                shared.pixels[i] = mix(from[i], to[i], part, whole);
            } else if (was_there) {
                going.pixels[i] = from[i];
            } else if (will_be_there) {
                coming.pixels[i] = to[i];
            }
        }
    }
};

} // namespace viewer_battle_unit
