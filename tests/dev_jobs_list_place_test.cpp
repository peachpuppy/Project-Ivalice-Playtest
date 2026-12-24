// When does the list of jobs stand on the lower screen? runtime/dev_jobs_list_place.hpp, with the states and ways that
// were recorded from the game (English, French and Spanish are the same).
#include "dev_jobs_list_place.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition)) {                                                                  \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);             \
            std::exit(1);                                                                    \
        }                                                                                    \
    } while (false)

namespace {

std::vector<uint8_t> memory(viewer_shop::ram_size);
constexpr uint32_t list_object = 0x02036000;

void write_word(uint32_t address, uint32_t value) {
    for (int byte = 0; byte < 4; ++byte) {
        memory[address - 0x02000000 + byte] = static_cast<uint8_t>(value >> (8 * byte));
    }
}

struct Recorded {
    uint32_t state;
    uint32_t way;
    bool is_on_screen; // in the picture after this one
    bool is_standing;
};

void check(const std::vector<Recorded>& pictures) {
    viewer_parts::Seen<viewer_jobs_list::Place> seen;
    const Recorded* before = nullptr;
    for (const Recorded& picture : pictures) {
        write_word(list_object + 0x78, picture.state);
        write_word(list_object + 0x60, picture.way);
        seen.step(viewer_jobs_list::read_place({memory.data()}));
        if (before) {
            CHECK(seen.now.is_on_screen == before->is_on_screen);
            CHECK(seen.now.is_standing == before->is_standing);
        }
        before = &picture;
    }
}

} // namespace

int main() {
    // The third place, behind two empty ones: a part can be anywhere in the game's list.
    write_word(viewer_parts::list + 2 * 4, list_object);
    write_word(list_object, viewer_jobs_list::list_kind);

    // The first time on this page. Before it moves, the list has the state of one that stands.
    check({{0x1f, 0, false, false},
           {0x11f, 0, false, false},
           {0x107, 1567, true, false},
           {0x107, 2896, true, false},
           {0x107, 3784, true, false},
           {7, 3784, true, true},
           {7, 3784, true, true}});
    // It goes out for a question, stays in the list of parts, and comes in again.
    check({{7, 3784, true, true},
           {0x107, 3784, true, false},
           {0x107, 2896, true, false},
           {0x107, 1567, true, false},
           {3, 1567, false, false},
           {7, 1567, false, false},
           {0x107, 0, false, false},
           {0x107, 1567, true, false}});

    write_word(viewer_parts::list + 2 * 4, 0);
    CHECK(!viewer_jobs_list::read_place({memory.data()}).is_on_screen);
    CHECK(!viewer_jobs_list::read_place({nullptr}).is_standing);
    std::puts("dev_jobs_list_place: PASS");
}
