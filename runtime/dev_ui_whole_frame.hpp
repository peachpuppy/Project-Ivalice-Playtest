#pragma once
// A window's frame never stands at two places.
//
// plan() looks at every card by itself. While a list slides in from below, the middle of its frame counts as a part of
// the heading and stays, and the ends that touch the screen's edge go to the edge of the 16:9 picture. A frame whose
// pieces should go to different places stays where the DS has it, and what lies on it stays with it. One that is still
// outside the DS screen goes to its edge: the DS does not show it yet. Comes after plan() and before the glide. Pure
// logic (tests/dev_ui_whole_frame_test.cpp).
#include "dev_ui_card_window.hpp"

namespace dev_ui {

class WholeFrames {
public:
    WholeFrames(const Card* cards, int count, Result& result)
        : cards_(cards), count_(std::min(count, max_cards)), result_(result), planned_(result) {}

    void run() {
        if (!is_one_torn()) {
            return;
        }
        const CardWindows frames(cards_, count_, [&](int a, int b) { return are_neighbours(a, b); });
        for (int k = 0; k < count_; ++k) {
            frame_of_[slot(k)] = frames.of(k);
        }
        for (int k = 0; k < count_; ++k) {
            if (frame_of_[slot(k)] == k && is_torn(k)) {
                bring_together(k);
            }
        }
    }

private:
    const Card* cards_;
    const int count_;
    Result& result_;
    const Result planned_;
    std::array<int, max_cards> frame_of_{};

    static size_t slot(int k) {
        return static_cast<size_t>(k);
    }

    static int area(const Card& card) {
        return (card.x1 - card.x0 + 1) * (card.y1 - card.y0 + 1);
    }

    bool is_piece(int k) const {
        return cards_[k].texture && !cards_[k].pointer && !is_bar_middle(cards_[k]);
    }

    bool are_neighbours(int a, int b) const {
        return is_piece(a) && is_piece(b) && are_pieces_of_one(cards_[a], cards_[b]);
    }

    bool is_one_torn() const {
        for (int a = 0; a < count_; ++a) {
            for (int b = a + 1; b < count_; ++b) {
                if (planned_.dx[slot(a)] != planned_.dx[slot(b)] && are_neighbours(a, b)) {
                    return true;
                }
            }
        }
        return false;
    }

    bool is_torn(int frame) const {
        for (int k = 0; k < count_; ++k) {
            if (frame_of_[slot(k)] == frame && planned_.dx[slot(k)] != planned_.dx[slot(frame)]) {
                return true;
            }
        }
        return false;
    }

    // The box around all pieces of the frame.
    Card outline(int frame) const {
        Card box = cards_[frame];
        for (int k = 0; k < count_; ++k) {
            if (frame_of_[slot(k)] == frame) {
                box.x0 = std::min(box.x0, cards_[k].x0);
                box.y0 = std::min(box.y0, cards_[k].y0);
                box.x1 = std::max(box.x1, cards_[k].x1);
                box.y1 = std::max(box.y1, cards_[k].y1);
            }
        }
        return box;
    }

    // The largest piece that already goes where the frame should go, or -1.
    int find_leader(int frame, const Card& box) const {
        constexpr int screen_width = 256;
        const bool is_outside = box.x1 < 0 || box.x0 >= screen_width;
        int leader = -1;
        for (int k = 0; k < count_; ++k) {
            const bool goes_there = is_outside == (planned_.dx[slot(k)] != 0);
            if (frame_of_[slot(k)] == frame && goes_there && (leader < 0 || area(cards_[k]) > area(cards_[leader]))) {
                leader = k;
            }
        }
        return leader;
    }

    void bring_together(int frame) {
        const Card box = outline(frame);
        const int leader = find_leader(frame, box);
        if (leader < 0) {
            return;
        }
        for (int k = 0; k < count_; ++k) {
            const bool goes_elsewhere = planned_.dx[slot(k)] != planned_.dx[slot(leader)];
            if (frame_of_[slot(k)] == frame || (goes_elsewhere && lies_on_frame(k, frame, box))) {
                result_.dx[slot(k)] = planned_.dx[slot(leader)];
                result_.bar[slot(k)] = planned_.bar[slot(leader)];
                result_.group[slot(k)] = planned_.group[slot(leader)];
            }
        }
    }

    // Only what plan() moves together with one of the frame's pieces: the text of another window can pass over it.
    bool lies_on_frame(int k, int frame, const Card& box) const {
        if (cards_[k].pointer || 2 * shared_area(cards_[k], box) < area(cards_[k])) {
            return false;
        }
        for (int piece = 0; piece < count_; ++piece) {
            if (frame_of_[slot(piece)] == frame && planned_.group[slot(piece)] == planned_.group[slot(k)]) {
                return true;
            }
        }
        return false;
    }

    static int shared_area(const Card& a, const Card& b) {
        const int width = std::min(a.x1, b.x1) - std::max(a.x0, b.x0) + 1;
        const int height = std::min(a.y1, b.y1) - std::max(a.y0, b.y0) + 1;
        return width > 0 && height > 0 ? width * height : 0;
    }
};

inline void keep_frames_whole(const Card* cards, int count, Result& result) {
    WholeFrames(cards, count, result).run();
}

} // namespace dev_ui
