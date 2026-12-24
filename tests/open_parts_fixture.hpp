#pragma once
// The game's list of open parts, for tests that write their own game memory (runtime/dev_page_parts.hpp reads it).
// The list has 28 places. A number beside it says how many are in use, but not where: a closed part leaves a gap,
// and a part may stand behind as many places as the number says.
#include "dev_page_parts.hpp"

// Only the first `part_count` places stay in use. Lowering the number alone would not close the parts behind it.
template <class WriteWord>
void set_open_part_count(WriteWord write_word, uint32_t part_count) {
    write_word(viewer_parts::list_count, part_count);
    for (uint32_t place = part_count; place < viewer_parts::places; ++place) {
        write_word(viewer_parts::list + 4 * place, 0u);
    }
}

// The part leaves a gap where it stood and stands in a place further on. The number in use stays the same.
template <class WriteWord>
void move_open_part(WriteWord write_word, uint32_t object, uint32_t from_place, uint32_t to_place) {
    write_word(viewer_parts::list + 4 * from_place, 0u);
    write_word(viewer_parts::list + 4 * to_place, object);
}
