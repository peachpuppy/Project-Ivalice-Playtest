// A name that is too wide gets narrower between its words: evenly, never inside a word, and no gap closes.
#include "dev_name_gaps.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

// Draws a name for which `#` or any letter is a column with ink and `.` a blank one.
std::string narrowed(const std::string& name, int room) {
    std::vector<bool> has_ink;
    for (const char column : name) {
        has_ink.push_back(column != '.');
    }
    std::string result;
    for (const int column : viewer_name_gaps::columns_to_draw(has_ink, room)) {
        result += name[static_cast<size_t>(column)];
    }
    return result;
}

void test_name_with_room_stays_as_it_is() {
    CHECK(narrowed("abc...de...f", 12) == "abc...de...f");
    CHECK(narrowed("abc...de...f.....", 12) == "abc...de...f"); // the blank end of a row is no part of the name
    CHECK(narrowed("..abc", 5) == "..abc");
}

void test_all_gaps_give_the_same() {
    CHECK(narrowed("abc...de...f...g", 13) == "abc..de..f..g");
    CHECK(narrowed("abc...de...f...g", 10) == "abc.de.f.g");
    CHECK(narrowed("abc...de...f...g", 15) == "abc..de...f...g");
    CHECK(narrowed("ab.....c...d", 10) == "ab...c...d"); // a wider gap gives first
}

void test_no_gap_closes() {
    CHECK(narrowed("abc...de...f", 4) == "abc.de.f");
    CHECK(narrowed("abcdef", 4) == "abcdef");
    CHECK(narrowed("", 4).empty());
    CHECK(narrowed("....", 2).empty());
}

} // namespace

int main() {
    test_name_with_room_stays_as_it_is();
    test_all_gaps_give_the_same();
    test_no_gap_closes();
    std::puts("dev name gaps: all checks passed");
}
