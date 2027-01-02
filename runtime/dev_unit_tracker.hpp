#pragma once
// Follows the unit whose page the game shows, picture by picture, and keeps everything our pages say about it. Called
// once a picture by the two window files. It writes nothing to the game's memory.
#include "dev_fitting_room_memory.hpp"
#include "dev_job_bar.hpp"
#include "dev_unit_page_on_screen.hpp"
#include "dev_unit_pages.hpp"
#include "dev_unit_values.hpp"
#include "dev_window_jobs.hpp" // Change Jobs: the step and the change column
#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_fitting_room {

// What the memory and the screens say in one picture of the game.
struct UnitPicture {
    const uint32_t* upper;
    const uint32_t* lower;
    Ram memory;
    Unit unit{};
    uint32_t room_step = 0;
    bool is_unit_menu = false; // not the shop's Fitting Room
    int item = 0;              // 0 = none
    int level = 0;             // the light of the game's page, 0..256; 0 = another page

    bool is_change_jobs() const { return room_step == viewer_jobs::change_jobs_step; }

    bool is_bright() const { return upper && level >= 256; }

    bool shows_whole_page() const { return is_bright() && info_top(upper); }

    bool is_black() const { return level == 0 && dark(upper) && dark(lower); }

    Step step() const {
        if (is_change_jobs()) {
            return Step::change_job;
        }
        return room_step == 0 ? Step::choose_unit : room_step == 2 ? Step::choose_slot : Step::try_item;
    }
};

inline UnitPicture read_unit_picture(const uint32_t* upper, const uint32_t* lower, const Ram& memory) {
    UnitPicture game{upper, lower, memory};
    game.unit = read_unit(memory, memory.u32(unit_ptr_addr));
    game.room_step = memory.u32(fitting_room_step_addr);
    game.is_unit_menu = memory.u32(fitting_room_flag_addr) == 0;
    const uint32_t item = memory.u32(viewer_shop::selected_item_addr);
    game.item = item <= static_cast<uint32_t>(viewer_shop::equipment_last) ? static_cast<int>(item) : 0;
    game.level = info_level(upper);
    return game;
}

struct Tracker : UnitValues {
    bool active = false;    // our pages can be shown: every value they need is known
    bool restored_job_change = false; // one picture for the Jobs card to resume its accepted change
    bool tracking = false;  // the game shows this unit's page (or the black before and after it)
    bool unit_menu = false; // not the shop's Fitting Room
    Step step = Step::choose_unit;
    bool set_abilities = false;            // the game's page Set Abilities is up
    viewer_jobs::UnitMenuState menu_state; // the list of the Unit Menu that is up, and its row
    viewer_jobs::JobChange job_change;     // only on Change Jobs: what the highlighted job changes
    int was_id = 0;                        // the item in the slot before another is tried on; 0 = none
    uint64_t key = 0;                      // a sum of everything the pages show
    int fade = 256;                        // the light of the game's page, 0..256
    unsigned since_info = 1000;            // pictures since the page was last seen
    int job_bar = 0;                       // filled columns of the bar at the job's name (dev_job_bar.hpp)
    unsigned unit_wait = 0;                // pictures the page of another unit was waited for
    // How many pictures our page stays without the game's page, without all values, and without the next unit's page.
    static constexpr unsigned hold_frames = 8, pending_frames = 30, unit_wait_frames = 12;

    // The caller saves this only while the accepted change is visible. An empty record has slot zero.
    // The slot is one-based. The two checksum words are low then high. No guest pointers or text are stored.
    using PriorJob = std::array<uint32_t, 18>;

    PriorJob save_prior_job(const uint32_t* upper, const uint8_t* ram) const {
        if (!ram || !upper || !job_hold || job_hold >= job_hold_frames || !active || !was_shown || !complete()) {
            return {};
        }
        const auto game = read_unit_picture(upper, nullptr, Ram{ram});
        if (!can_keep_job(game) || unit.job == game.unit.job || !same_roster_unit(game.unit) ||
            !page_shows(upper, unit, equipment) || shows_live_job(game)) {
            return {};
        }
        const int attack = digits.read(upper, prior_attack_row);
        const int evasion = digits.read(upper, prior_evasion_row);
        if (attack < 0 || evasion < 0 || attack != value(viewer_shop::attack) ||
            evasion != value(viewer_shop::evasion)) {
            return {};
        }

        PriorJob words{};
        words[slot_number] = 1 + (unit.record - roster_addr) / unit_record_size;
        words[unit_number] = static_cast<uint32_t>(unit.unit_number);
        words[name_id] = static_cast<uint32_t>(unit.name_id);
        words[current_job] = static_cast<uint32_t>(game.unit.job);
        words[old_job] = static_cast<uint32_t>(unit.job);
        for (size_t slot = 0; slot < equipment_slots; ++slot) {
            words[first_item + slot] = static_cast<uint32_t>(unit.equipment[slot]);
        }
        words[second_set] = static_cast<uint32_t>(unit.a_ability_set_2);
        words[reaction] = static_cast<uint32_t>(unit.r_ability);
        words[passive] = static_cast<uint32_t>(unit.p_ability);
        words[elapsed] = job_hold;
        words[shown_attack] = static_cast<uint32_t>(attack);
        words[shown_evasion] = static_cast<uint32_t>(evasion);
        const uint64_t sum = job_checksum(words, game);
        words[sum_low] = static_cast<uint32_t>(sum);
        words[sum_high] = static_cast<uint32_t>(sum >> 32);
        return words;
    }

    // Try once after the first ordinary update from the loaded record. That update supplies the
    // current owner, validated text lists and digit shapes. A refusal leaves its result untouched.
    bool restore_prior_job(const PriorJob& words, const uint32_t* upper, const uint8_t* ram) {
        if (!ram || !upper || !words[slot_number] || active || was_shown || job_hold) return false;
        const auto game = read_unit_picture(upper, nullptr, Ram{ram});
        if (!can_keep_job(game) || key != key_of(game) || !same_roster_unit(game.unit) ||
            unit.job != game.unit.job || words[old_job] == words[current_job] ||
            words[slot_number] != 1 + (unit.record - roster_addr) / unit_record_size ||
            words[unit_number] != static_cast<uint32_t>(unit.unit_number) ||
            words[name_id] != static_cast<uint32_t>(unit.name_id) ||
            words[current_job] != static_cast<uint32_t>(unit.job) || !words[elapsed] ||
            words[elapsed] >= job_hold_frames || shows_live_job(game)) {
            return false;
        }
        const uint64_t sum = job_checksum(words, game);
        if (words[sum_low] != static_cast<uint32_t>(sum) || words[sum_high] != sum >> 32) return false;

        Tracker prior = *this;
        if (!prior.read_prior_job(words, game)) return false;
        prior.job_hold = words[elapsed];
        prior.key = 0; // Compare the live record again on the next picture, even if its values did not change.
        prior.active = prior.was_shown = true;
        prior.restored_job_change = true;
        prior.pending = 0;
        ++prior.version;
        *this = prior;
        return true;
    }

    // Slots do not show stats. Carry the last confirmed Evasion through Help
    // so Back can draw the roster while the game's stat page is still opening.
    // Zero means unknown for both the stat and each two-bit icon palette.
    using HelpHint = std::array<uint32_t, 4>;
    HelpHint equipment_hint(uint32_t evasion_code, uint32_t palettes) const {
        Checksum sum;
        sum.add(evasion_code);
        sum.add(palettes);
        sum.add(unit.record);
        sum.add(unit.unit_number);
        sum.add(unit.name_id);
        sum.add(unit.job);
        sum.add(unit.level);
        for (int item : unit.equipment) sum.add(item);
        for (int number : unit.internal) sum.add(number);
        return {evasion_code, palettes, static_cast<uint32_t>(sum.value), static_cast<uint32_t>(sum.value >> 32)};
    }

    HelpHint save_equipment_hint(const viewer_shop::IconMemory* icons = nullptr) const {
        static_assert(viewer_shop::icon_palettes == 3 && equipment_slots <= 15);
        uint32_t palettes = 0;
        for (int i = 0; icons && i < equipment_slots; ++i) {
            const int id = unit.equipment[i];
            if (icons->known(id)) palettes |= uint32_t(icons->get(id) + 1) << (2 * i);
        }
        const bool confirmed = active && evasion_known && static_cast<uint32_t>(unit.evasion_base) <= 255;
        return equipment_hint(confirmed ? unit.evasion_base + 1 : 0, palettes);
    }

    void restore_equipment_hint(uint32_t slot, const HelpHint& hint, viewer_shop::IconMemory* icons = nullptr) {
        if (!tracking || !slot || slot != stable_menu_slot(true) || hint[0] > 256 ||
            (hint[1] >> (2 * equipment_slots)) || hint != equipment_hint(hint[0], hint[1])) return;
        for (int i = 0; icons && i < equipment_slots; ++i) {
            const int id = unit.equipment[i];
            const int code = (hint[1] >> (2 * i)) & 3;
            if (code && id > 0 && id < viewer_shop::icon_count && !icons->known(id))
                icons->pal[static_cast<size_t>(id)] = static_cast<int8_t>(code - 1);
        }
        if (evasion_known || !hint[0]) return;
        unit.evasion_base = static_cast<int>(hint[0] - 1);
        evasion_known = true;
        show();
        ++version;
    }

    // For a saved state on any page of a unit of the clan. Only Evasion is not in the game's memory. All zero: nothing
    // to keep.
    HelpHint save_page_values() const {
        const bool has_page = tracking && active && complete() && !job_hold && stable_menu_slot(true) != 0;
        const int of_items = stat_value(unit, viewer_shop::evasion, equipment); // while evasion_base is not known
        const int evasion = evasion_known ? unit.evasion_base : drawn_evasion - of_items;
        if (!has_page || evasion < 0 || evasion > 255) return {};
        return equipment_hint(static_cast<uint32_t>(evasion) + 1, 0);
    }

    uint32_t stable_menu_slot(bool slot_help = false) const {
        if (!unit_menu || !unit.roster || !unit.ok || unit.is_recruit) return 0;
        // Equipment Help has no stat digits to settle. Its card already checked the
        // covered slots against the visible part of the equipment list.
        if (!slot_help && (!active || step != Step::choose_unit || fade != 256 ||
                           page_stable < page_stable_frames || !complete())) return 0;
        return 1 + (unit.record - roster_addr) / unit_record_size;
    }

    // A saved, settled command menu need not spend another four frames learning its values.
    // Read the digits from the restored page only if it still describes this roster entry.
    void restore_unit_menu(uint32_t slot, const uint32_t* upper, const uint8_t* ram) {
        if (!upper || !ram || active || !tracking || !unit_menu || !unit.ok || !unit.roster ||
            unit.is_recruit || step != Step::choose_unit || slot != 1 + (unit.record - roster_addr) / unit_record_size)
            return;
        const auto game = read_unit_picture(upper, nullptr, Ram{ram});
        if (!game.shows_whole_page() || !same_roster_unit(game.unit) || key != key_of(game)) return;
        read_page_of_new_job(upper);
        if (complete()) {
            show();
            ++version;
        }
    }

    // Set after loading a state with View Abilities open in a battle, for one picture. The game's menu names that page
    // only for units of the clan, and a guest or an enemy could not be taken over there otherwise.
    bool is_battle_ability_page_loaded = false;

    // A state was loaded with this unit's page open in a battle: the page stood when it was saved, so its values are
    // taken at once. They must agree with the unit's record.
    void take_loaded_page(const uint32_t* upper, const uint8_t* ram) {
        if (!upper || !ram || active || !tracking || !unit.ok) {
            return;
        }
        const auto game = read_unit_picture(upper, nullptr, Ram{ram});
        if (!game.shows_whole_page() || key != key_of(game)) {
            return;
        }
        read_page_of_new_job(upper);
        if (complete()) {
            show();
            ++version;
        }
    }

    void leave() {
        restored_job_change = false;
        menu_state = {};
        if (tracking || active) {
            tracking = active = false;
            was_shown = false;
            pending = 0;
            unit = Unit{};
            was_id = 0;
            key = 0;
            forget_drawn_values();
            job_hold = 0;
            set_abilities = false;
            ++version;
        }
    }

    void update(const uint32_t* upper, const uint32_t* lower, const uint8_t* ram) {
        restored_job_change = false;
        taking_ability_page = false;
        const Ram memory{ram};
        if (!memory.p || is_item_list_at_equipment_step(memory)) {
            leave();
            return;
        }
        follow(read_unit_picture(upper, lower, memory));
        if (taking_ability_page && unit.ok) {
            // That page shows none of the unit's values, and its card needs only the record: no waiting for them.
            active = was_shown = true;
            pending = 0;
            mark_set_abilities(true);
        }
        taking_ability_page = is_battle_ability_page_loaded = false;
    }

private:
    bool was_shown = false;
    unsigned pending = 0;             // pictures the values of a new unit were waited for
    bool taking_ability_page = false; // this picture: a unit is taken over on Set Abilities, not on its own page
    unsigned job_hold = 0;            // pictures the unit before a change of job was kept
    static constexpr unsigned job_hold_frames = 600;
    uint64_t page_owner = 0; // the number and the name as drawn in the last picture

    enum PriorWord : size_t {
        slot_number, unit_number, name_id, current_job, old_job, first_item,
        second_set = first_item + equipment_slots, reaction, passive, elapsed,
        shown_attack, shown_evasion, sum_low, sum_high
    };
    static_assert(sum_high + 1 == PriorJob{}.size());
    static constexpr int prior_attack_row = 4, prior_evasion_row = 2; // rows of the unit's stat column

    bool can_keep_job(const UnitPicture& game) const {
        return tracking && unit_menu && !set_abilities && step == Step::change_job &&
               menu_state.page == viewer_jobs::UnitMenuPage::unknown && game.is_unit_menu &&
               game.is_change_jobs() && game.shows_whole_page() && game.unit.ok &&
               record_ok(game.memory, game.unit.record) && !is_item_list_at_equipment_step(game.memory) &&
               viewer_jobs::read_unit_menu(game.memory, game.room_step).page == viewer_jobs::UnitMenuPage::unknown;
    }

    // Everything else shown on the card must still be available unchanged from this record.
    bool same_roster_unit(const Unit& live) const {
        return unit.ok && unit.roster && !unit.is_recruit && unit.record == live.record &&
               unit.unit_number == live.unit_number && unit.name_id == live.name_id &&
               unit.level == live.level && unit.exp == live.exp && unit.mvp == live.mvp &&
               unit.hp == live.hp && unit.max_hp == live.max_hp && unit.mp == live.mp &&
               unit.max_mp == live.max_mp && unit.speed == live.speed && unit.internal == live.internal;
    }

    bool shows_live_job(const UnitPicture& game) const {
        std::array<Item, equipment_slots> worn{};
        for (size_t slot = 0; slot < worn.size(); ++slot) {
            worn[slot] = viewer_shop::read_item(game.memory, game.unit.equipment[slot]);
        }
        return page_shows(game.upper, game.unit, worn);
    }

    // The title bar can gleam while the values stand still. Only the drawn digits identify the values.
    static uint64_t job_checksum(const PriorJob& words, const UnitPicture& game) {
        Checksum sum;
        for (size_t i = 0; i < sum_low; ++i) sum.add(words[i]);
        const auto& live = game.unit;
        for (int number : {live.level, live.exp, live.mvp, live.hp, live.max_hp, live.mp, live.max_mp,
                           live.speed, live.a_ability_set_1, live.a_ability_set_2, live.r_ability, live.p_ability}) {
            sum.add(static_cast<uint32_t>(number));
        }
        for (int number : live.internal) sum.add(static_cast<uint32_t>(number));
        for (int item : live.equipment) sum.add(static_cast<uint32_t>(item));
        sum.add(PageDigits::checksum(game.upper));
        return sum.value;
    }

    bool read_prior_job(const PriorJob& words, const UnitPicture& game) {
        if (!words[old_job] || words[old_job] >= viewer_shop::job_name_count ||
            words[second_set] >= ability_set_name_count || words[reaction] >= viewer_shop::ability_name_count ||
            words[passive] >= viewer_shop::ability_name_count) {
            return false;
        }
        const Ram& memory = game.memory;
        const uint32_t row = job_table_addr + words[old_job] * job_row_size;
        if (!memory.ok(row, job_row_size)) return false;
        unit.job = static_cast<int>(words[old_job]);
        unit.race = memory.u8(row + job_race);
        unit.move = memory.u8(row + job_move);
        unit.jump = memory.u8(row + job_jump);
        unit.bare_hands = memory.u8(row + job_bare_hands);
        unit.a_ability_set_1 = memory.u16(row + job_a_ability_set);
        if (unit.a_ability_set_1 >= ability_set_name_count) return false;
        unit.a_ability_set_2 = static_cast<int>(words[second_set]);
        unit.r_ability = static_cast<int>(words[reaction]);
        unit.p_ability = static_cast<int>(words[passive]);
        unit.has_items_line = has_items_line(memory, unit.record, unit.job);
        for (size_t slot = 0; slot < equipment.size(); ++slot) {
            const uint32_t id = words[first_item + slot];
            if (id > viewer_shop::equipment_last) return false;
            unit.equipment[slot] = static_cast<int>(id);
            named(memory, equipment[slot], unit.equipment[slot]);
            if (id && (!equipment[slot].ok || !equipment[slot].name[0])) return false;
        }
        read_texts(memory, game.item);
        if (!name[0] || !job_name[0] || !has_ability_names()) {
            return false;
        }
        forget_drawn_values();
        evasion_known = false;
        read_page_of_new_job(game.upper);
        return drawn_attack >= 0 && drawn_evasion >= 0 &&
               static_cast<uint32_t>(drawn_attack) == words[shown_attack] &&
               static_cast<uint32_t>(drawn_evasion) == words[shown_evasion];
    }

    // The Item List's upper screen has the colours of the unit's page, and after a look at the jobs of an item it also
    // has the step of Change Equipment. No unit is shown there, and none may be taken over when the list closes: its
    // card would be drawn in the light of the upper screen, which is still black then.
    static bool is_item_list_at_equipment_step(const Ram& memory) {
        return memory.u32(fitting_room_step_addr) != 0 && viewer_unit_pages::items(memory).open;
    }

    void follow(const UnitPicture& game) {
        follow_menu(game);
        if (is_ability_page(game) && !takes_unit_on_ability_page(game)) {
            return;
        }
        if (!taking_ability_page) {
            mark_set_abilities(false);
        }
        since_info = game.level > 0 ? 0 : std::min(since_info + 1, 1000u);
        if (!is_page_up(game)) {
            leave();
            return;
        }
        if (!taking_ability_page && unit_change_pending(game)) {
            show();
            return;
        }
        follow_page(game);
        find_lists(game.memory);
        const uint64_t new_key = key_of(game);
        const bool has_same_key = new_key == key;
        if (!has_same_key && job_change_pending(game)) {
            show();
            return;
        }
        if (has_same_key) {
            look_for_evasion(game.memory);
        } else {
            key = new_key;
            if (game.unit.record != unit.record) {
                job_bar = 0; // never the last unit's, also where the new one's cannot be read
            }
            change_unit(game.memory, game.unit);
            if (step == Step::change_job && game.shows_whole_page()) {
                read_page_of_new_job(game.upper);
            }
            read_texts(game.memory, game.item);
            ++version;
        }
        const bool has_values = step == Step::choose_unit || step == Step::change_job;
        const uint64_t previous_page_hash = page_hash;
        read_page(game.upper, has_values && !taking_ability_page && game.shows_whole_page());
        read_job_bar(game.upper);
        // After loading mid-change the record can already have its new job. The first matching
        // page then arrives without another change to the key.
        if (has_same_key && !active && unit_menu && unit.roster && step == Step::change_job &&
            previous_page_hash != page_hash && !complete()) {
            read_page_of_new_job(game.upper);
            if (complete()) {
                ++version;
            }
        }
        show();
    }

    void read_job_bar(const uint32_t* upper) {
        const int bar = viewer_job_bar::read(upper);
        if (bar >= 0 && bar != job_bar) {
            job_bar = bar;
            ++version;
        }
    }

    void follow_menu(const UnitPicture& game) {
        const bool was_ability_page =
            active && (game.unit.record == unit.record || set_abilities) && menu_state.shows_abilities();
        const bool has_menu = game.unit.ok && game.unit.roster && !game.unit.is_recruit && game.is_unit_menu;
        menu_state = has_menu ? viewer_jobs::read_unit_menu(game.memory, game.room_step, was_ability_page)
                              : viewer_jobs::UnitMenuState{};
    }

    void mark_set_abilities(bool is_up) {
        if (set_abilities != is_up) {
            set_abilities = is_up;
            ++version;
        }
    }

    // Set Abilities has the colours of the unit's page but none of its values. The game's menu knows the page also
    // where an empty slot shows no list; the screen knows it also where the menu cannot be read.
    bool is_ability_page(const UnitPicture& game) const {
        const bool is_in_menu = game.upper && menu_state.shows_abilities();
        return (is_in_menu && (active || game.level >= 256)) || (game.level > 0 && abilities_top(game.upper));
    }

    // Another unit by L or R, or the page was up before this unit was read. False: nothing more to do in this picture.
    bool takes_unit_on_ability_page(const UnitPicture& game) {
        if (active && game.unit.ok && game.unit.record == unit.record && game.room_step <= 2) {
            is_page_of_last_picture(game.upper, game.is_bright()); // remembers whose page is drawn
            unit_wait = 0;
            mark_set_abilities(true);
            tracking = true;
            since_info = 0;
            fade = game.level;
            return false;
        }
        const bool is_named = menu_state.shows_abilities() || is_battle_ability_page_loaded;
        if (!(game.upper && is_named) || game.room_step != 0) {
            leave();
            return false;
        }
        if (active && set_abilities && ability_unit_pending(game)) {
            return false;
        }
        taking_ability_page = true;
        return true;
    }

    // The page may be black between the shop and the room, and it is drawn anew for a picture or two between two steps.
    bool is_page_up(const UnitPicture& game) const {
        return game.unit.ok && (game.room_step <= 2 || game.is_change_jobs()) &&
               viewer_shop::item_table_ok(game.memory) &&
               (game.level > 0 || game.is_black() || (tracking && since_info <= hold_frames));
    }

    void follow_page(const UnitPicture& game) {
        tracking = true;
        if (game.level > 0) {
            fade = game.level;
        } else if (game.is_black()) {
            fade = 0;
        }
        if (game.is_unit_menu != unit_menu) {
            unit_menu = game.is_unit_menu;
            ++version;
        }
        step = game.step();
        job_change = game.is_change_jobs() ? viewer_jobs::read_job_change(game.memory) : viewer_jobs::JobChange{};
        if (step != Step::try_item) {
            const auto& worn = game.unit.equipment;
            const bool is_worn = std::find(worn.begin(), worn.end(), game.item) != worn.end();
            was_id = step == Step::choose_slot && is_worn ? game.item : 0;
        }
    }

    // Everything the pages show goes into it. The texts are read again only when it changes.
    uint64_t key_of(const UnitPicture& game) const {
        constexpr uint32_t record_bytes = 0x54; // the part of a unit's record that the pages show
        Checksum sum;
        sum.add(game.unit.record);
        sum.add(game.room_step);
        sum.add(static_cast<uint64_t>(game.item));
        sum.add(static_cast<uint64_t>(was_id));
        for (int change : job_change.changes) {
            sum.add(static_cast<uint32_t>(change));
        }
        for (uint32_t offset = 0; offset < record_bytes; offset += 4) {
            sum.add(game.memory.u32(game.unit.record + offset));
        }
        sum.add(static_cast<uint64_t>(game.unit.a_ability_set_1));
        if (game.unit.name_id == hero_name_id) {
            for (uint32_t offset = 0; offset < hero_name_bytes; offset += 4) {
                sum.add(game.memory.u32(hero_name_addr + offset));
            }
        }
        for (uint32_t list :
             {text.charset, text.item_names, text.ability_names, text.job_names, unit_names, set_names}) {
            sum.add(list);
        }
        return sum.value;
    }

    // After "Yes" the game writes the new job into the record at once, but its page keeps the old one through the
    // animation of about 150 pictures. Our page changes together with the game's.
    bool job_change_pending(const UnitPicture& game) {
        const bool is_new_job = step == Step::change_job && was_shown && unit.ok && game.unit.ok &&
                                game.unit.record == unit.record &&
                                (game.unit.job != unit.job || game.unit.equipment != unit.equipment);
        if (is_new_job && still_shows_old_job(game) && ++job_hold <= job_hold_frames) {
            return true;
        }
        job_hold = 0;
        return false;
    }

    bool still_shows_old_job(const UnitPicture& game) const {
        if (game.shows_whole_page()) {
            std::array<Item, equipment_slots> new_equipment{};
            for (int slot = 0; slot < equipment_slots; ++slot) {
                new_equipment[slot] = viewer_shop::read_item(game.memory, game.unit.equipment[slot]);
            }
            if (page_shows(game.upper, game.unit, new_equipment)) {
                return false;
            }
            if (page_shows(game.upper, unit, equipment)) {
                return true;
            }
        }
        // The numbers cannot be read in this picture. That ends the wait only when the game is back at its list of
        // jobs.
        return job_hold > 0 && menu_state.page != viewer_jobs::UnitMenuPage::jobs;
    }

    // The game changes the unit's address one picture before it draws that unit's page (four pictures on Change Jobs).
    // Until then the page's numbers are still those of the unit before, and so is everything we show. The number and
    // the name on the page tell when it has been drawn: they are never the same for two units of the clan, or for two
    // enemies.
    bool is_page_of_last_picture(const uint32_t* upper, bool has_page) {
        const uint64_t before = page_owner;
        page_owner = has_page ? checksum_of_owner(upper) : 0;
        return page_owner && page_owner == before;
    }

    static uint64_t checksum_of_owner(const uint32_t* upper) {
        Checksum sum;
        for (int y = 0; y < 14; ++y) {
            for (int x = 0; x < 118; ++x) {
                sum.add(upper[y * 256 + x] & 0xffffffu);
            }
        }
        return sum.value;
    }

    bool unit_change_pending(const UnitPicture& game) {
        const bool is_old_page = is_page_of_last_picture(game.upper, game.shows_whole_page());
        const bool is_same_step =
            (game.room_step == 0 && step == Step::choose_unit) || (game.is_change_jobs() && step == Step::change_job);
        const bool is_other_unit = unit.ok && game.unit.ok && game.unit.record != unit.record;
        const bool is_waiting =
            is_old_page && is_same_step && is_other_unit && game.is_unit_menu && unit_menu && was_shown;
        return keeps_waiting(is_waiting);
    }

    bool ability_unit_pending(const UnitPicture& game) {
        return keeps_waiting(is_page_of_last_picture(game.upper, game.is_bright()));
    }

    bool keeps_waiting(bool is_waiting) {
        if (is_waiting && ++unit_wait <= unit_wait_frames) {
            return true;
        }
        unit_wait = 0;
        return false;
    }

    // While the game draws the page of another unit ours stays, with two values missing at most. Once the page stands
    // still and a value cannot be read, the game's own page is shown.
    void show() {
        if (complete()) {
            active = true;
            was_shown = true;
            pending = 0;
        } else {
            active = was_shown && page_stable < page_stable_frames && ++pending < pending_frames;
        }
    }
};

} // namespace viewer_fitting_room
