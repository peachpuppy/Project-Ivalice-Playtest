#pragma once
// One wide page turning into the next: over eight pictures the old page fades into the new one.
// Used by Dispatch (dev_dispatch_view.hpp), the pages of the Clan Menu (dev_clan_transition.hpp), the Item List, the Shop
// and the Fitting Room.
// It only mixes two finished pages. Which page is up, and when it changes, is the caller's to say.
#include "dev_window_layout.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace viewer_pages {

class Dissolve {
public:
    using Canvas = std::vector<uint32_t>;
    using Rect = viewer_layout::Rect;
    static constexpr int pictures = 8;
    static constexpr int canvas_width = 384, canvas_height = 216;

    // `shown` is what the player sees now. It may itself be a mix: a second change goes on from there.
    // `changed_parts` are the places where the two pages differ. Everything else comes from the newest picture at once,
    // so that a unit that walks beside them is never seen in two poses. Places of a change that is still running go on.
    void start(const Canvas& shown, std::vector<Rect> changed_parts = {{0, 0, canvas_width, canvas_height}}) {
        old_page = shown;
        if (is_running()) {
            changed_parts.insert(changed_parts.end(), changing.begin(), changing.end());
        }
        changing = std::move(changed_parts);
        step = 0;
    }

    void stop() { step = pictures; }

    bool is_running() const { return step < pictures; }

    // Writes the next picture on the way to `page` into `shown`. Returns whether the old page is still in it.
    // Nothing on the picture can be touched while that is so.
    bool draw(const Canvas& page, Canvas& shown) {
        if (is_running()) {
            ++step;
        }
        shown = page;
        if (!is_running() || old_page.size() != page.size()) {
            stop();
            return false;
        }
        for (const Rect& part : changing) {
            mix_in_old_page(part, page, shown);
        }
        return true;
    }

private:
    void mix_in_old_page(const Rect& part, const Canvas& page, Canvas& shown) const {
        const int rows = static_cast<int>(shown.size()) / canvas_width;
        const int left = std::max(part.x, 0), right = std::min(part.x + part.w, canvas_width);
        const int top = std::max(part.y, 0), bottom = std::min(part.y + part.h, rows);

        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                const size_t i = static_cast<size_t>(y) * canvas_width + x;
                shown[i] = mix(old_page[i], page[i]);
            }
        }
    }

    uint32_t mix(uint32_t old_pixel, uint32_t new_pixel) const {
        const unsigned old_share = static_cast<unsigned>(pictures - step), new_share = static_cast<unsigned>(step);
        uint32_t mixed = 0;
        for (const int channel : {0, 8, 16}) {
            const unsigned sum = (old_pixel >> channel & 255) * old_share + (new_pixel >> channel & 255) * new_share;
            mixed |= (sum + pictures / 2) / pictures << channel;
        }
        return mixed;
    }

    Canvas old_page;
    std::vector<Rect> changing;
    int step = pictures;
};

// For a card that shows several kinds of page and draws each of them finished: a change of the kind dissolves.
// Used by the Shop and the Fitting Room (list and Item Info).
class SoftPageChange {
public:
    using Canvas = Dissolve::Canvas;
    static constexpr int own_motion = 0; // a kind that comes and goes with a motion of its own

    // Call before the next picture is drawn. `canvas` holds what the player sees; the finished page comes back into it.
    void begin_picture(Canvas& canvas) {
        shown = canvas;
        if (dissolve.is_running()) {
            canvas.swap(finished_page);
        }
    }

    // Call with the finished page of this picture. Returns whether the old page is still in it: then nothing on it can be
    // touched.
    bool end_picture(int new_kind, Canvas& canvas) {
        if (new_kind == own_motion) {
            dissolve.stop();
        } else if (kind != own_motion && new_kind != kind) {
            dissolve.start(shown);
        }
        kind = new_kind;
        if (!dissolve.is_running()) {
            return false;
        }
        const bool is_mixed = dissolve.draw(canvas, finished_page);
        canvas.swap(finished_page);
        return is_mixed;
    }

    int current_kind() const { return kind; }
    void reset() { *this = {}; }

private:
    Dissolve dissolve;
    Canvas shown;
    Canvas finished_page; // while two pages share the picture
    int kind = own_motion;
};

} // namespace viewer_pages
