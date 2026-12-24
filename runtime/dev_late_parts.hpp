#pragma once
// Parts of a page that the game brings in after the page itself, or takes away before it, such as the Back button.
// A part whose place is still empty while the page already stands fades in there, and one that goes fades out. Without
// this it would come or go from one picture to the next.
// Used by Dispatch (dev_dispatch_view.hpp).
#include "dev_page_dissolve.hpp"
#include <algorithm>
#include <utility>
#include <vector>

namespace viewer_pages {

class LateParts {
public:
    using Canvas = Dissolve::Canvas;
    using Rect = Dissolve::Rect;

    // For each new picture of a page: `shown` is what the player sees now, `complete_now` the places of the parts that
    // the new picture has. On another page than before nothing is late: the pages dissolve into each other as a whole.
    void next_picture(bool is_same_page, const Canvas& shown, std::vector<Rect> complete_now) {
        if (is_same_page) {
            std::vector<Rect> changed_parts = missing_in(complete, complete_now);
            const std::vector<Rect> parts_that_left = missing_in(complete_now, complete);
            changed_parts.insert(changed_parts.end(), parts_that_left.begin(), parts_that_left.end());
            if (!changed_parts.empty()) dissolve.start(shown, std::move(changed_parts));
        }
        complete = std::move(complete_now);
    }

    void draw(Canvas& canvas) {
        if (!dissolve.is_running()) return;
        dissolve.draw(canvas, mixed);
        canvas.swap(mixed);
    }

    void clear() {
        dissolve.stop();
        complete.clear();
    }

private:
    // The parts of `candidates` that `parts` does not have.
    static std::vector<Rect> missing_in(const std::vector<Rect>& parts, const std::vector<Rect>& candidates) {
        std::vector<Rect> missing;
        for (const Rect& part : candidates) {
            if (std::find(parts.begin(), parts.end(), part) == parts.end()) missing.push_back(part);
        }
        return missing;
    }

    Dissolve dissolve;
    std::vector<Rect> complete;
    Canvas mixed;
};

} // namespace viewer_pages
