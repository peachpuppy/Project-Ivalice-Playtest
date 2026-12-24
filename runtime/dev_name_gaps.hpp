#pragma once
// Makes a name of the game narrower when our page has less room for it than the DS list. Every letter stays as it is:
// only the blank columns between the words are taken away, as evenly as possible, and one always stays.
// Used by the Bazaar's lists (dev_bazaar_cards.hpp); made so that other lists can use it too.
#include <cstddef>
#include <numeric>
#include <vector>

namespace viewer_name_gaps {

constexpr int narrowest_gap = 1;

struct Gap {
    int begin = 0; // its first blank column
    int width = 0;
    int kept = 0; // so many of its columns are still drawn
};

// The blank columns between two columns with ink. What is blank before the first or behind the last letter is no gap.
inline std::vector<Gap> find_gaps(const std::vector<bool>& has_ink) {
    std::vector<Gap> gaps;
    int last_ink = -1;
    int column = 0;
    for (const bool ink : has_ink) {
        if (ink) {
            const int blank = column - last_ink - 1;
            if (last_ink >= 0 && blank > 0) {
                gaps.push_back({last_ink + 1, blank, blank});
            }
            last_ink = column;
        }
        ++column;
    }
    return gaps;
}

// The widest gap gives the next column, so all of them end with nearly the same width.
inline void narrow(std::vector<Gap>& gaps, int columns_too_many) {
    for (; columns_too_many > 0; --columns_too_many) {
        Gap* widest = nullptr;
        for (Gap& gap : gaps) {
            if (!widest || gap.kept > widest->kept) {
                widest = &gap;
            }
        }
        if (!widest || widest->kept <= narrowest_gap) {
            return;
        }
        --widest->kept;
    }
}

// The columns to draw side by side, up to the last letter. There are more of them than `room` when the gaps cannot
// give enough.
inline std::vector<int> columns_to_draw(const std::vector<bool>& has_ink, int room) {
    int end = static_cast<int>(has_ink.size());
    while (end > 0 && !has_ink[static_cast<size_t>(end - 1)]) {
        --end;
    }
    std::vector<int> columns(static_cast<size_t>(end));
    std::iota(columns.begin(), columns.end(), 0);

    std::vector<Gap> gaps = find_gaps(has_ink);
    narrow(gaps, end - room);
    // From the last gap to the first: the places of the gaps before it stay valid.
    for (auto gap = gaps.rbegin(); gap != gaps.rend(); ++gap) {
        columns.erase(columns.begin() + gap->begin + gap->kept, columns.begin() + gap->begin + gap->width);
    }
    return columns;
}

} // namespace viewer_name_gaps
