#pragma once
// What stands on the page of a quest: letters, pictures of items and talents, the bars behind the rewards, the card of a
// destination. All of it is copied from the DS screen, except the page's own empty ground, which our page draws itself.
//
// So a piece that we do not know comes along by itself.
// Called by viewer_pub_cards::draw_notice, for the Pub and for the Clan Menu.
#include "dev_window_layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer_quest_content {

struct Point {
    int x, y;
};

// The game lets a little of the picture behind the page shine through, so its ground has many colours. All of them lie in
// this range. Measured over the paper of the Clan Menu and over a Pub's room: red 158 to 195, green 73 to 105, blue 48 to
// 85. The range goes a little further, for a Pub with brighter or darker things in it.
inline bool has_ground_colour(uint32_t pixel) {
    const int red = static_cast<int>(pixel >> 16 & 255);
    const int green = static_cast<int>(pixel >> 8 & 255);
    const int blue = static_cast<int>(pixel & 255);
    const bool is_in_range = red >= 154 && red <= 204 && green >= 70 && green <= 118 && blue >= 44 && blue <= 94;
    return is_in_range && red - green >= 56 && red - green <= 112;
}

class Content {
public:
    // `at(x, y)` is a pixel of the DS screen, `is_letter(pixel)` tells the colours of the lettering.
    template<class At, class IsLetter>
    Content(viewer_layout::Rect area, At at, IsLetter is_letter)
        : area_(area), kinds_(static_cast<size_t>(area.w * area.h), Kind::content) {
        for (int y = 0; y < area.h; ++y) {
            for (int x = 0; x < area.w; ++x) {
                if (has_ground_colour(at(area.x + x, area.y + y))) kind({x, y}) = Kind::unknown;
            }
        }
        for (int y = 0; y < area.h; ++y) {
            for (int x = 0; x < area.w; ++x) {
                if (kind({x, y}) == Kind::unknown) judge_patch({x, y}, at, is_letter);
            }
        }
    }

    // x and y are places on the DS screen, inside the area.
    bool has(int x, int y) const {
        return kinds_[static_cast<size_t>((y - area_.y) * area_.w + x - area_.x)] == Kind::content;
    }

private:
    enum class Kind : uint8_t { content, unknown, ground };

    Kind& kind(Point place) { return kinds_[static_cast<size_t>(place.y * area_.w + place.x)]; }
    bool is_inside(Point place) const { return place.x >= 0 && place.y >= 0 && place.x < area_.w && place.y < area_.h; }

    // A patch of the ground's colours is ground if it reaches the edge of the area, or if only letters stand around it, as
    // inside an "o". Otherwise it belongs to a picture: a brown glove has these colours too.
    template<class At, class IsLetter>
    void judge_patch(Point first, At at, IsLetter is_letter) {
        bool is_ground = false, has_only_letters_around = true;
        patch_.assign(1, first);
        kind(first) = Kind::ground;
        for (size_t next = 0; next < patch_.size(); ++next) {
            const Point place = patch_[next];
            const std::array<Point, 4> beside{{{place.x - 1, place.y}, {place.x + 1, place.y},
                                               {place.x, place.y - 1}, {place.x, place.y + 1}}};
            for (const Point& other : beside) {
                if (!is_inside(other)) {
                    is_ground = true;
                } else if (kind(other) == Kind::unknown) {
                    kind(other) = Kind::ground;
                    patch_.push_back(other);
                } else if (kind(other) == Kind::content && !is_letter(at(area_.x + other.x, area_.y + other.y))) {
                    has_only_letters_around = false;
                }
            }
        }
        if (is_ground || has_only_letters_around) return;
        for (const Point& place : patch_) kind(place) = Kind::content;
    }

    viewer_layout::Rect area_;
    std::vector<Kind> kinds_;
    std::vector<Point> patch_;
};

} // namespace viewer_quest_content
