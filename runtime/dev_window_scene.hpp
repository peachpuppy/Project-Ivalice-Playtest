#pragma once
// A summon over both DS screens (dev_two_screen_scene.hpp) in the window's 16:9 view: one picture over the whole view,
// without the battle's cards and buttons. The DS shows none of them over the summon either.
// Used by the Windows and the Linux window (compose_single).
#include "dev_window_hud.hpp"
#include <cstdint>
#include <vector>

namespace viewer_scene {

class View {
public:
    // The finished picture's scene, or nullptr when it is an ordinary picture.
    void set(const uint32_t* pixels, unsigned width, unsigned height) {
        is_shown_ = pixels != nullptr;
        if (!is_shown_) {
            return;
        }
        width_ = static_cast<int>(width);
        height_ = static_cast<int>(height);
        pixels_.assign(pixels, pixels + static_cast<size_t>(width) * height);
    }

    bool is_shown() const { return is_shown_; }
    const uint32_t* pixels() const { return pixels_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }

    // Exactly where the battle's own 16:9 picture lies: both have the same shape.
    viewer_layout::Rect place(int view_width, int view_height) const {
        const int width_at_one_screen = width_ * viewer_hud::screen_h / height_;
        return viewer_hud::wide_box(view_width, view_height, width_at_one_screen);
    }

private:
    std::vector<uint32_t> pixels_;
    int width_ = 0, height_ = 0;
    bool is_shown_ = false;
};

} // namespace viewer_scene
