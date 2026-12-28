#pragma once
// The way to a new place in the 16:9 picture.
//
// dev_ui::plan() decides for every picture anew where each card of the game's interface stands. This file lets a
// card go there in steps instead of being there at once. It remembers every textured card of the last picture,
// also one that was not moved: with only the moved ones known, a card that stood at its DS place and got another
// one was there in one picture.
//
// Two things belong to a card, its shift now and the shift it is going to:
//  - While the DS card moves, opens or changes its size, a new target counts at once. A card that stands still on
//    the DS keeps its place against anything that only passes: it takes a new target when plan() has wanted one
//    for patient_pictures, and its whole group goes with it.
//  - The way there always goes on, a few columns a picture, whether the DS card moves or not.
// A new card goes with the card it belongs to. Without any it is at its place at once.
// What hangs together on the DS has one shift in every picture: the window decides, not the piece.
#include "dev_ui_card_window.hpp"

namespace dev_ui {

class Glide {
public:
    Glide(const Card* cards, int count, Result& result, LastPicture& memory, int step)
        : cards_(cards), count_(std::min(count, max_cards)), step_(step), result_(result), memory_(memory),
          planned_(result.dx), was_bar_(result.bar), target_(result.dx) {}

    void run() {
        match_with_last_picture();
        if (a_still_card_should_go_elsewhere()) {
            find_longest_waits();
            keep_still_cards();
            keep_what_goes_with_still_cards();
        }
        start_new_cards();
        if (something_is_on_the_way()) {
            give_each_window_one_shift();
        }
        move();
        remember();
    }

private:
    template <class T> using PerCard = std::array<T, max_cards>;

    const Card* cards_;
    const int count_;
    const int step_;
    Result& result_;
    LastPicture& memory_;
    const PerCard<int> planned_;  // the shift plan() wants
    const PerCard<bool> was_bar_; // plan()'s bars; move() takes some of them out of result_.bar
    PerCard<int> target_;         // the shift the card is going to
    PerCard<int> before_{};       // index of the same card in the memory; only with `known_before_`
    PerCard<int> from_{};         // the shift it comes from
    PerCard<bool> known_before_{};
    PerCard<bool> has_start_{};   // `from_` is known: the same card, or a new one that goes with another
    PerCard<bool> stands_{};      // at the very same place of the DS screen as in the last picture
    PerCard<bool> still_{};       // stands_, and so does what lies under it
    PerCard<int> longest_wait_{}; // per group (its root); a bar is a group of its own

    static size_t slot(int i) {
        return static_cast<size_t>(i);
    }

    static int area(const Card& card) {
        return (card.x1 - card.x0 + 1) * (card.y1 - card.y0 + 1);
    }

    bool can_glide(int k) const {
        return cards_[k].texture && !cards_[k].pointer;
    }

    size_t group_of(int k) const {
        return slot(result_.group[slot(k)]);
    }

    const RememberedCard& last(int k) const {
        return memory_.cards[slot(before_[slot(k)])];
    }

    static bool lies_on(const Card& upper, const Card& lower) {
        constexpr int margin = 2;
        return upper.x0 >= lower.x0 - margin && upper.x1 <= lower.x1 + margin &&
               upper.y0 >= lower.y0 - margin && upper.y1 <= lower.y1 + margin;
    }

    // A window that opens changes the depth of all the others: at the very same place the palette is enough. Not for
    // a letter, where another window's letter can lie. It goes with its group.
    static bool has_same_picture(const RememberedCard& old, const Card& card) {
        const bool same_palette = ((old.texture ^ card.texture) & palette_and_format) == 0;
        return old.texture == card.texture || (same_palette && area(card) > letter_area);
    }

    static bool has_same_size(const RememberedCard& old, const Card& card) {
        return old.x1 - old.x0 == card.x1 - card.x0 && old.y1 - old.y0 == card.y1 - card.y0;
    }

    static bool is_same(const RememberedCard& old, const Card& card) {
        const bool same_place = old.x0 == card.x0 && old.x1 == card.x1 && old.y0 == card.y0 && old.y1 == card.y1;
        return same_place && has_same_picture(old, card);
    }

    // The columns times rows that two cards share.
    template <class A, class B> static int shared_area(const A& a, const B& b) {
        const int width = std::min(a.x1, b.x1) - std::max(a.x0, b.x0) + 1;
        const int height = std::min(a.y1, b.y1) - std::max(a.y0, b.y0) + 1;
        return width > 0 && height > 0 ? width * height : 0;
    }

    enum Bond { none, touches, lies_over, next_piece };

    // How surely `a` goes with `b`.
    static Bond bond(const Card& a, const Card& b) {
        const bool neighbours = a.texture == b.texture && are_close(a, b);
        if (neighbours && a.y0 == b.y0 && a.y1 == b.y1) {
            return next_piece;
        }
        const int shared = shared_area(a, b);
        if (shared > 0 && 2 * shared >= area(a)) {
            return lies_over;
        }
        return neighbours ? touches : none;
    }

    // The card that `k` goes with among those that `accepts` lets through, or -1.
    template <class Accepts> int find_host(int k, const Accepts& accepts) const {
        int host = -1;
        int best_area = 0;
        Bond best_bond = none;
        for (int j = 0; j < count_; ++j) {
            if (j == k || !can_glide(j) || !accepts(j)) {
                continue;
            }
            const Bond found = bond(cards_[k], cards_[j]);
            const int size = area(cards_[j]);
            if (found != none && (found > best_bond || (found == best_bond && size > best_area))) {
                best_bond = found;
                best_area = size;
                host = j;
            }
        }
        return host;
    }

    // Step 1: which card of the last picture is it? The one at the very same place, or else the one of the same
    // picture that shares most of its area. The game may change a window's depth while it moves: then the size counts.
    void match_with_last_picture() {
        int expected = 0; // the game lays the cards out in the same order: look behind the last one first
        for (int k = 0; k < count_; ++k) {
            if (!can_glide(k)) {
                continue;
            }
            bool exact = false;
            const int found = find_in_memory(cards_[k], expected, exact);
            if (found < 0) {
                continue;
            }
            before_[slot(k)] = found;
            known_before_[slot(k)] = true;
            has_start_[slot(k)] = true;
            from_[slot(k)] = memory_.cards[slot(found)].dx;
            stands_[slot(k)] = exact && !is_bar_middle(cards_[k]);
            expected = found + 1;
        }
    }

    struct Candidate {
        int index = -1;
        int shared = 0;

        void offer(int m, int area) {
            if (area > shared) {
                index = m;
                shared = area;
            }
        }
    };

    int find_in_memory(const Card& card, int expected, bool& exact) const {
        exact = true;
        if (expected < memory_.count && is_same(memory_.cards[slot(expected)], card)) {
            return expected;
        }
        Candidate same_depth;
        Candidate other_depth;
        for (int m = 0; m < memory_.count; ++m) {
            const RememberedCard& old = memory_.cards[slot(m)];
            if (is_same(old, card)) {
                return m;
            }
            if (old.texture == card.texture) {
                same_depth.offer(m, shared_area(old, card));
            } else if (has_same_picture(old, card) && has_same_size(old, card)) {
                other_depth.offer(m, shared_area(old, card));
            }
        }
        exact = false;
        return same_depth.index >= 0 ? same_depth.index : other_depth.index;
    }

    // Step 2: a card that stands still on the DS keeps its place for a while.
    bool a_still_card_should_go_elsewhere() const {
        for (int k = 0; k < count_; ++k) {
            if (stands_[slot(k)] && last(k).target != planned_[slot(k)]) {
                return true;
            }
        }
        return false;
    }

    // Letter by letter, each one that let go would be called back by a neighbour that still waits. So the longest wait
    // in a group counts for all of it.
    void find_longest_waits() {
        for (int k = 0; k < count_; ++k) {
            if (known_before_[slot(k)] && last(k).target != planned_[slot(k)]) {
                int& longest = longest_wait_[group_of(k)];
                longest = std::max(longest, last(k).waited_pictures);
            }
        }
    }

    bool waited_enough(int k) const {
        return longest_wait_[group_of(k)] >= patient_pictures;
    }

    // A page's own header goes with the page: where the greater part of a group moves, all of it does.
    void keep_still_cards() {
        PerCard<int> standing_part{}; // per group: how much more of it stands than moves
        for (int k = 0; k < count_; ++k) {
            if (!cards_[k].pointer && !was_bar_[slot(k)]) {
                standing_part[group_of(k)] += stands_[slot(k)] ? area(cards_[k]) : -area(cards_[k]);
            }
        }
        for (int k = 0; k < count_; ++k) {
            const bool stays = stands_[slot(k)] && standing_part[group_of(k)] >= 0 && !waited_enough(k);
            if (stays && what_lies_under_stands(k)) {
                still_[slot(k)] = true;
                target_[slot(k)] = last(k).target;
            }
        }
    }

    // The same letter can come to lie where another window's letter was: it stands only if the window under it does.
    bool what_lies_under_stands(int k) const {
        int largest = area(cards_[k]);
        bool stands = true;
        for (int j = 0; j < count_; ++j) {
            const bool same_group = group_of(j) == group_of(k) && !was_bar_[slot(j)] && !cards_[j].pointer;
            if (j != k && same_group && area(cards_[j]) > largest && lies_on(cards_[k], cards_[j])) {
                largest = area(cards_[j]);
                stands = stands_[slot(j)];
            }
        }
        return stands;
    }

    void keep_what_goes_with_still_cards() {
        for (int k = 0; k < count_; ++k) {
            if (still_[slot(k)] || cards_[k].pointer || waited_enough(k)) {
                continue;
            }
            const int host = find_host(k, [&](int j) {
                const bool may_belong = group_of(j) == group_of(k) || was_bar_[slot(j)] || was_bar_[slot(k)];
                return still_[slot(j)] && may_belong;
            });
            if (host < 0 || target_[slot(host)] == planned_[slot(host)]) {
                continue;
            }
            target_[slot(k)] = target_[slot(host)];
            if (!has_start_[slot(k)]) {
                has_start_[slot(k)] = true;
                from_[slot(k)] = from_[slot(host)];
            }
        }
    }

    // Step 3: a new card starts where the card stands that it belongs to: the next piece of the same window, or what
    // it lies on, or else the group that it came to. The lines behind "Commence" run farther in one picture than
    // their end piece is wide, so the end is a new card each time.
    void start_new_cards() {
        const PerCard<bool> had_start = has_start_;
        PerCard<bool> group_known{};
        PerCard<int> group_from{};
        for (int k = 0; k < count_; ++k) {
            const bool goes_as_planned = had_start[slot(k)] && target_[slot(k)] == planned_[slot(k)];
            if (goes_as_planned && !was_bar_[slot(k)] && !cards_[k].pointer && !group_known[group_of(k)]) {
                group_known[group_of(k)] = true;
                group_from[group_of(k)] = from_[slot(k)];
            }
        }
        for (int k = 0; k < count_; ++k) {
            if (had_start[slot(k)] || !can_glide(k)) {
                continue;
            }
            if (!is_bar_middle(cards_[k]) && start_with_next_piece(k, had_start)) {
                continue;
            }
            if (was_bar_[slot(k)] || !group_known[group_of(k)]) {
                continue;
            }
            const int host = find_host(k, [&](int j) { return had_start[slot(j)] && group_of(j) == group_of(k); });
            has_start_[slot(k)] = true;
            from_[slot(k)] = host >= 0 ? from_[slot(host)] : group_from[group_of(k)];
        }
    }

    // Also where the end touches a bar and was taken for a part of it.
    bool start_with_next_piece(int k, const PerCard<bool>& had_start) {
        const int host = find_host(k, [&](int j) {
            const bool gliding = !was_bar_[slot(j)] || from_[slot(j)];
            return had_start[slot(j)] && gliding && bond(cards_[k], cards_[j]) == next_piece;
        });
        if (host < 0) {
            return false;
        }
        has_start_[slot(k)] = true;
        from_[slot(k)] = from_[slot(host)];
        return true;
    }

    // Step 4: the pieces of one window go together, whatever is known of each. What the greater part of the window
    // remembers counts, so one piece that was taken for another cannot lead it astray.
    bool something_is_on_the_way() const {
        for (int k = 0; k < count_; ++k) {
            const size_t card = slot(k);
            if (has_start_[card] && (from_[card] != target_[card] || target_[card] != planned_[card])) {
                return true;
            }
        }
        return false;
    }

    void give_each_window_one_shift() {
        const CardWindows windows(cards_, count_, [&](int a, int b) {
            const bool same_kind = was_bar_[slot(a)] == was_bar_[slot(b)];
            const bool may_join = can_glide(a) && can_glide(b) && same_kind;
            return may_join && group_of(a) == group_of(b) && planned_[slot(a)] == planned_[slot(b)];
        });
        PerCard<int> window{};
        for (int k = 0; k < count_; ++k) {
            window[slot(k)] = windows.of(k);
        }
        const PerCard<int> leader = find_leaders(window);
        for (int k = 0; k < count_; ++k) {
            const int first = leader[slot(window[slot(k)])];
            if (first >= 0 && first != k) {
                has_start_[slot(k)] = true;
                from_[slot(k)] = from_[slot(first)];
                target_[slot(k)] = target_[slot(first)];
            }
        }
    }

    // For each window a piece that stands for most of its area, or -1 where nothing is known.
    PerCard<int> find_leaders(const PerCard<int>& window) const {
        PerCard<int> leader{};
        leader.fill(-1);
        PerCard<int> votes{}; // for the first piece that goes this way
        for (int k = 0; k < count_; ++k) {
            if (!has_start_[slot(k)]) {
                continue;
            }
            int first = 0;
            while (window[slot(first)] != window[slot(k)] || !goes_the_same_way(first, k)) {
                ++first; // ends at `k` itself
            }
            votes[slot(first)] += known_before_[slot(k)] ? area(cards_[k]) : 0;
            int& best = leader[slot(window[slot(k)])];
            if (best < 0 || votes[slot(first)] > votes[slot(best)]) {
                best = first;
            }
        }
        return leader;
    }

    bool goes_the_same_way(int a, int b) const {
        const bool both_start = has_start_[slot(a)] && has_start_[slot(b)];
        return both_start && from_[slot(a)] == from_[slot(b)] && target_[slot(a)] == target_[slot(b)];
    }

    // Step 5: one step on the way. A bar at its DS place is left alone: its ends have their own rule.
    void move() {
        for (int k = 0; k < count_; ++k) {
            const size_t card = slot(k);
            const bool resting_bar = was_bar_[card] && (!has_start_[card] || (!from_[card] && !target_[card]));
            if (cards_[k].pointer || resting_bar) {
                continue;
            }
            const int way = target_[card] - from_[card];
            result_.dx[card] = has_start_[card] ? from_[card] + std::clamp(way, -step_, step_) : target_[card];
            if (result_.dx[card]) {
                result_.bar[card] = false;
            }
        }
    }

    // Step 6: what the next picture needs to know.
    void remember() {
        PerCard<int> waited{};
        for (int k = 0; k < count_; ++k) {
            if (known_before_[slot(k)] && target_[slot(k)] != planned_[slot(k)]) {
                waited[slot(k)] = last(k).waited_pictures + 1;
            }
        }
        memory_.count = 0;
        for (int k = 0; k < count_; ++k) {
            if (!can_glide(k)) {
                continue;
            }
            const Card& card = cards_[k];
            const int going_to = result_.bar[slot(k)] ? 0 : target_[slot(k)];
            memory_.cards[slot(memory_.count++)] = {card.x0, card.y0, card.x1, card.y1, card.texture,
                                               result_.dx[slot(k)], going_to, waited[slot(k)]};
        }
    }
};

inline void glide(const Card* cards, int count, Result& result, LastPicture& memory, int step = ease_step) {
    Glide(cards, count, result, memory, step).run();
}

} // namespace dev_ui
