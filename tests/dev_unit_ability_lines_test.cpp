// The lines under ABILITIES (runtime/dev_unit_ability_lines.hpp): how many a unit has and in which order. The numbers of
// the units are recorded from the game's memory (Dec 29); the memory around them is made up.
#include "dev_unit_ability_lines.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_fitting_room;

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "Ability lines check failed at line %d\n", __LINE__); \
            std::exit(1);                                                             \
        }                                                                             \
    } while (false)

// What the game has about a unit's abilities, in its record and in the row of its job.
struct Recorded {
    int job, flags, first_set, second_set, reaction, passive;
    uint8_t job_extras_byte;
};
constexpr Recorded all_filled{14, 0x88, 14, 15, 829, 858, 0x24}; // of the clan, every slot filled
constexpr Recorded beginner{45, 0x80, 2, 0, 0, 0, 0x24};         // of the clan, only the first set
constexpr Recorded with_items{1, 0x88, 1, 86, 0, 0, 0x24};       // of the clan, "Items" chosen as the second set
constexpr Recorded evert{29, 0x49b, 26, 24, 836, 882, 0x64};     // the Alchemist of quest 13
constexpr int alchemist = 29;

struct Memory {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(viewer_shop::ram_size, 0);

    void put(uint32_t address, int value) {
        bytes[address - viewer_shop::ram_base] = static_cast<uint8_t>(value & 0xff);
        bytes[address - viewer_shop::ram_base + 1] = static_cast<uint8_t>(value >> 8);
    }
    void put_byte(uint32_t address, int value) {
        bytes[address - viewer_shop::ram_base] = static_cast<uint8_t>(value);
    }
    void put_unit(uint32_t record, const Recorded& unit) {
        put_byte(record + 0x06, unit.job);
        put(record + record_flags, unit.flags);
        put(record + 0x0C, 12); // a name, so that the record counts as a unit
        put_byte(record + 0x0F, unit.second_set);
        put_byte(record + 0x1A, 20);
        put(record + 0x34, 100);
        put(record + 0x36, 100);
        put(record + 0x4E, unit.reaction);
        put(record + 0x50, unit.passive);
        const uint32_t job_row = job_table_addr + static_cast<uint32_t>(unit.job) * job_row_size;
        put(job_row + job_a_ability_set, unit.first_set);
        put_byte(job_row + job_extras, unit.job_extras_byte);
    }
    AbilityLines lines(uint32_t record) const {
        const Unit unit = read_unit(Ram{bytes.data()}, record);
        CHECK(unit.ok);
        return ability_lines(unit);
    }
};

static bool is_line(const AbilityLine& line, AbilityKind kind, int number) {
    return line.kind == kind && line.number == number;
}

static void check_four_lines(const Recorded& unit) {
    Memory memory;
    memory.put_unit(roster_addr, unit);
    const AbilityLines lines = memory.lines(roster_addr);
    CHECK(lines.count == AbilityLines::usual_count && !lines.has_items_line());
    CHECK(is_line(lines.line[0], AbilityKind::action_set, unit.first_set));
    CHECK(is_line(lines.line[1], AbilityKind::action_set, unit.second_set));
    CHECK(is_line(lines.line[2], AbilityKind::reaction, unit.reaction));
    CHECK(is_line(lines.line[3], AbilityKind::passive, unit.passive));
}

static void check_five_lines(const AbilityLines& lines, const Recorded& unit) {
    CHECK(lines.count == AbilityLines::max_count && lines.has_items_line());
    CHECK(is_line(lines.line[0], AbilityKind::action_set, unit.first_set));
    CHECK(is_line(lines.line[1], AbilityKind::action_set, unit.second_set));
    CHECK(is_line(lines.line[AbilityLines::items_line], AbilityKind::action_set, items_ability_set));
    CHECK(is_line(lines.line[3], AbilityKind::reaction, unit.reaction));
    CHECK(is_line(lines.line[4], AbilityKind::passive, unit.passive));
}

// An empty slot keeps its line, and "Items" as a chosen set is no line more.
static void test_usual_units() {
    check_four_lines(all_filled);
    check_four_lines(beginner);
    check_four_lines(with_items);
}

// An Alchemist has "Items" besides its two sets: as an enemy, and in the player's own clan, also with nothing else set.
static void test_alchemist() {
    Memory memory;
    memory.put_unit(battle_records_addr, evert);
    memory.put(battle_unit_list_addr, static_cast<int>(battle_records_addr & 0xffff));
    memory.put(battle_unit_list_addr + 2, static_cast<int>(battle_records_addr >> 16));
    check_five_lines(memory.lines(battle_records_addr), evert);

    Recorded own = evert;
    own.flags = 0x88;
    own.second_set = own.reaction = own.passive = 0;
    memory.put_unit(roster_addr, own);
    check_five_lines(memory.lines(roster_addr), own);
}

// The game never adds "Items" to a record with this flag, nor to one without a job.
static void test_no_items_line() {
    Memory memory;
    Recorded flagged = evert;
    flagged.flags |= record_without_extras;
    memory.put_unit(roster_addr, flagged);
    CHECK(memory.lines(roster_addr).count == AbilityLines::usual_count);

    memory.put_byte(job_table_addr + job_extras, job_brings_items); // the row of "no job"
    CHECK(!has_items_line(Ram{memory.bytes.data()}, roster_addr + unit_record_size, 0));
    CHECK(!has_items_line(Ram{nullptr}, roster_addr, alchemist));
}

int main() {
    test_usual_units();
    test_alchemist();
    test_no_items_line();
    std::printf("dev_unit_ability_lines: PASS\n");
    return 0;
}
