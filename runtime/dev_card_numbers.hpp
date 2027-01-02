#pragma once
// One number for each picture the Unit Menu's cards can show. When the number changes, the window dissolves from the old
// picture to the new one (viewer_unit_info::Presenter). Two cards with one number would replace each other in a single
// picture, and one of them would fade as the other does: Set Abilities and Change Equipment both had an 18 for a while
// (Dec 22). So every number stands here, once, and a second use does not compile.
#include <cstddef>
#include <cstdint>

namespace viewer_card_number {
enum Number : uint64_t {
    none=0,
    plain_roster=1,change_jobs=2,
    ability_sets=3,ability_info=18,ability_choices=19,ability_lists=22, // Set Abilities; lists: the sets for an A slot
    roster_card=10,unit_menu=11,manual_sort=12,
    gear_jobs=15,gear_items=16,gear_slots=17,                   // Change Equipment
    item_abilities=20,item_jobs=21,                             // R on its inventory, and L there
    battle_status=23,                                           // Unit Info in a battle: buffs and debuffs
};
constexpr uint64_t all[]={none,plain_roster,change_jobs,ability_sets,ability_info,ability_choices,ability_lists,roster_card,unit_menu,manual_sort,
                          gear_jobs,gear_items,gear_slots,item_abilities,item_jobs,battle_status};
template<size_t n> constexpr bool different(const uint64_t (&list)[n]){
    for(size_t i=0;i<n;++i)for(size_t j=0;j<i;++j)if(list[i]==list[j])return false;
    return true;
}
static_assert(different(all),"two cards of the Unit Menu with one number");
// Pages that are mostly text: they fade through the panel's blue, one after the other, so that no two texts lie on each
// other. The equipment slots are not among them.
constexpr bool text_page(uint64_t id){
    return id==ability_sets || id==ability_info || id==ability_choices || id==ability_lists || id==gear_jobs || id==gear_items ||
           id==item_abilities || id==item_jobs;
}
} // namespace viewer_card_number
