// The language the game itself is using, read from its memory. The one place that knows: pages of our own ask here,
// they never guess it from text or pixels.
#pragma once
#include <cstdint>

namespace dev_game_language {
// The numbers are the game's own (they also number its text files). It has a German text too, but this US version
// never selects it (its code turns German into English), so German and any other value count as English.
enum class Language {english=0,spanish=2,french=3};
// Signed byte, written from the console's language, the save chip's language record or the title's Language menu.
// Found in the game's code (reader 0x0201D63C, writer 0x0201D64C) and 0 in every English memory picture we have.
// Read in running games on Dec 22: 3 in French, 2 in Spanish. The save chip's record ("LANG" and this number, at
// 0xFFBB) decides it when the game starts.
constexpr uint32_t language_addr=0x02125A1Eu,main_ram=0x02000000u;
inline Language from_byte(uint8_t v){return v==2?Language::spanish:v==3?Language::french:Language::english;}
// `ram` = the game's 4 MB main memory (null: English).
inline Language read(const uint8_t* ram){return ram?from_byte(ram[language_addr-main_ram]):Language::english;}
}
