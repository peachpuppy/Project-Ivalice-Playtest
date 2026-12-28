#pragma once
// The unit whose page the game shows (Unit Menu, Fitting Room, battle), read from the game's memory, and the battle's
// Unit Info panel. This file only brings the parts together:
//   dev_fitting_room_memory.hpp   where the game keeps the unit and the step
//   dev_unit_record.hpp           a unit in the memory
//   dev_unit_page_on_screen.hpp   tests on the DS screens for the game's page
//   dev_unit_page_digits.hpp      the numbers on that page
//   dev_unit_tracker.hpp          follows the unit from picture to picture (with dev_unit_texts.hpp,
//   dev_unit_values.hpp) dev_battle_unit_panel.hpp     the battle's panel (with dev_battle_unit_blocks.hpp)
// The pages outside a battle are cards of their own (dev_fitting_cards.hpp, dev_unit_page.hpp). Nothing here writes to
// the game's memory.
#include "dev_battle_unit_panel.hpp"
#include "dev_unit_tracker.hpp"
