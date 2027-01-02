#pragma once
// The battle's objective and law in the 16:9 view, newly drawn: the Judge card and the narrow tab beside the game's list
// of privileges. The DS shows them on its upper screen, under the Judge.
//
// Start reading at dev_law_card.hpp. The window reads the law with read() (dev_law_state.hpp), asks card_width() and calls
// render_card(); dev_window_layers.hpp puts the card on the battlefield. After a broken law dev_window_broken_law.hpp
// takes over.
#include "dev_law_card.hpp"
#include "dev_law_drawing.hpp"
#include "dev_law_screen_line.hpp"
#include "dev_law_state.hpp"
#include "dev_law_tab.hpp"
#include "dev_law_text.hpp"
#include "dev_widescreen_assets.hpp"
