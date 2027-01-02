#pragma once
// The eight values of the unit that our pages show. Most follow from the unit's record and its equipment. Evasion comes
// from the numbers the game prepares for its own page. What the memory does not have (Attack and Evasion of an enemy)
// is read from that page. No value is ever guessed. Second part of the tracker (dev_unit_tracker.hpp).
#include "dev_unit_page_digits.hpp"
#include "dev_unit_page_on_screen.hpp"
#include "dev_unit_texts.hpp"
#include <array>
#include <cstdint>
#include <iterator>

namespace viewer_fitting_room {

// The values from top to bottom, as the game's page has them.
constexpr viewer_shop::Stat page_stats[8] = {viewer_shop::move,   viewer_shop::jump,      viewer_shop::evasion,
                                             viewer_shop::speed,  viewer_shop::attack,    viewer_shop::defense,
                                             viewer_shop::magick, viewer_shop::resistance};

struct UnitValues : UnitTexts {
    const viewer_shop::PageArt* page_art = nullptr; // the pictures of the page's digits; set by the window
    bool digits_seeded = false;
    PageDigits digits;
    bool evasion_known = false; // from the memory
    unsigned evasion_retry = 0;
    static constexpr unsigned evasion_retry_frames = 15;
    // The game keeps its page values for one picture only while the page is still black. In English and French that is
    // the picture in which the unit's address comes, in Spanish the one after it. So the first pictures are all looked
    // at.
    static constexpr unsigned evasion_first_tries = 8;
    int drawn_attack = -1, drawn_evasion = -1; // as read from the page; -1 = not read
    // The page shows another Attack than we have added up. No unit of the clan is known for which it does.
    bool page_attack = false;
    uint64_t page_hash = 0;
    unsigned page_stable = 0; // pictures the page's numbers have been the same
    static constexpr unsigned page_stable_frames = 4;

    // Attack and Evasion as the game drew them where the memory does not have them; -1 = not known yet.
    int value(viewer_shop::Stat stat) const {
        if (stat == viewer_shop::attack && attack_from_page()) {
            return drawn_attack;
        }
        if (stat == viewer_shop::evasion && !(unit.roster && evasion_known)) {
            return drawn_evasion;
        }
        return stat_value(unit, stat, equipment);
    }

    bool complete() const {
        return unit.roster ? (evasion_known || drawn_evasion >= 0) : (drawn_attack >= 0 && drawn_evasion >= 0);
    }

    void forget_drawn_values() {
        drawn_attack = drawn_evasion = -1;
        page_attack = false;
    }

    // Values that are known for this unit stay while only the step or the item changes: Change Jobs has no values in
    // the memory, and the pages of the slots and of the list show no numbers.
    void change_unit(const Ram& memory, const Unit& new_unit) {
        const bool is_same = unit.ok && unit.record == new_unit.record && unit.job == new_unit.job &&
                             unit.equipment == new_unit.equipment;
        const bool keeps_evasion = is_same && evasion_known;
        const int kept_evasion = unit.evasion_base;
        const int kept_drawn_attack = drawn_attack, kept_drawn_evasion = drawn_evasion;
        const bool kept_page_attack = page_attack;
        unit = new_unit;
        forget_drawn_values();
        page_stable = 0;
        evasion_retry = 0;
        for (int slot = 0; slot < equipment_slots; ++slot) {
            named(memory, equipment[slot], unit.equipment[slot]);
        }
        if (!find_evasion(memory) && keeps_evasion) {
            evasion_known = true;
            unit.evasion_base = kept_evasion;
        }
        if (is_same && !evasion_known && kept_drawn_evasion >= 0) {
            drawn_evasion = kept_drawn_evasion;
            drawn_attack = kept_drawn_attack;
            page_attack = kept_page_attack;
        }
    }

    // The game writes its page values some pictures after the page has come.
    void look_for_evasion(const Ram& memory) {
        if (evasion_known) {
            return;
        }
        ++evasion_retry;
        const bool is_time = evasion_retry <= evasion_first_tries || evasion_retry % evasion_retry_frames == 0;
        if (is_time && find_evasion(memory)) {
            ++version;
        }
    }

    // Reads Attack and Evasion once the page has stayed the same for a few pictures.
    void read_page(const uint32_t* upper, bool shows_values) {
        if (page_art && !digits_seeded) {
            digits.seed(*page_art);
            digits_seeded = true;
        }
        if (!shows_values) {
            page_stable = 0;
            return;
        }
        const uint64_t hash = PageDigits::checksum(upper);
        if (hash != page_hash) {
            page_hash = hash;
            page_stable = 0;
            return;
        }
        if (++page_stable < page_stable_frames || !learn_digits(upper)) {
            return;
        }
        const int new_attack = digits.read(upper, attack_row), new_evasion = digits.read(upper, evasion_row);
        if (unit.roster && !evasion_known && new_attack < 0) {
            return; // the Attack is not confirmed yet
        }
        const bool new_page_attack = unit.roster && new_attack >= 0 && new_attack != own_value(viewer_shop::attack);
        if (new_attack != drawn_attack || new_evasion != drawn_evasion || new_page_attack != page_attack) {
            drawn_attack = new_attack;
            drawn_evasion = new_evasion;
            page_attack = new_page_attack;
            ++version;
        }
    }

    // After a change of job the page already shows the new unit: read at once, so that no value is ever missing.
    void read_page_of_new_job(const uint32_t* upper) {
        if (evasion_known || !page_shows(upper, unit, equipment)) {
            return;
        }
        const int new_attack = digits.read(upper, attack_row), new_evasion = digits.read(upper, evasion_row);
        if (new_attack >= 0 && new_evasion >= 0) {
            drawn_attack = new_attack;
            drawn_evasion = new_evasion;
            page_attack = unit.roster && new_attack != own_value(viewer_shop::attack);
        }
    }

    // The page has the numbers of this unit, as far as they follow from its record.
    bool page_shows(const uint32_t* upper, const Unit& wanted, const std::array<Item, equipment_slots>& items) const {
        for (const KnownRow& known : known_rows) {
            if (digits.read(upper, known.row) != stat_value(wanted, known.stat, items)) {
                return false;
            }
        }
        return true;
    }

private:
    struct KnownRow {
        int row;
        viewer_shop::Stat stat;
    };

    static constexpr int evasion_row = 2, attack_row = 4; // on the game's page
    static constexpr KnownRow known_rows[] = {{0, viewer_shop::move},   {1, viewer_shop::jump},
                                              {3, viewer_shop::speed},  {5, viewer_shop::defense},
                                              {6, viewer_shop::magick}, {7, viewer_shop::resistance}};

    int own_value(viewer_shop::Stat stat) const { return stat_value(unit, stat, equipment); }

    bool attack_from_page() const { return !unit.roster || page_attack; }

    // Evasion is more than the sum of the equipment. The rest is found in the values the game prepares for its page.
    bool find_evasion(const Ram& memory) {
        evasion_known = false;
        unit.evasion_base = 0;
        if (!unit.roster) {
            return false; // the page has none for enemies and guests
        }
        const int on_page =
            page_evasion(memory, own_value(viewer_shop::attack), own_value(viewer_shop::defense),
                         own_value(viewer_shop::magick), own_value(viewer_shop::resistance),
                         own_value(viewer_shop::move), own_value(viewer_shop::jump), own_value(viewer_shop::speed));
        const int of_items = own_value(viewer_shop::evasion);
        if (on_page >= of_items) {
            evasion_known = true;
            unit.evasion_base = on_page - of_items;
        }
        return evasion_known;
    }

    // The rows with known values teach the digits and check them. The Attack of a unit of the clan is one of them only
    // when the game's page values have confirmed it (evasion_known).
    bool learn_digits(const uint32_t* upper) {
        int rows[std::size(known_rows) + 1], values[std::size(known_rows) + 1];
        int count = 0;
        for (const KnownRow& known : known_rows) {
            rows[count] = known.row;
            values[count++] = own_value(known.stat);
        }
        if (unit.roster && evasion_known) {
            rows[count] = attack_row;
            values[count++] = own_value(viewer_shop::attack);
        }
        if (!digits.learn(upper, rows, values, count)) {
            return false;
        }
        for (int i = 0; i < count; ++i) {
            if (digits.read(upper, rows[i]) != values[i]) {
                return false;
            }
        }
        return true;
    }
};

} // namespace viewer_fitting_room
