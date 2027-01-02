#pragma once
// Which page of the Pub is open and how far its parts have come in, from the game's memory. The same in every language,
// and whatever lies behind the page. Memory is one picture ahead of the DS screens (viewer_parts::Seen).
#include "dev_page_parts.hpp"
#include "dev_pub_drawing.hpp"
#include "dev_pub_notice.hpp"
#include "dev_quest_numbers.hpp"
#include "dev_window_shop.hpp"

namespace viewer_pub_cards {

// Which of the Pub's quest pages the game has open. The Pub's room widget points at its open list and its open notice;
// all its lists share the list widget, and the low byte of +0x84 tells them apart (measured for the Clan Trials card,
// dev_pub_trials.hpp). A quest and a trial share the notice widget (dev_pub_notice.hpp). Never decided from pixels.
enum class QuestPage : uint8_t { none, list, notice };

// Two of the lists have quests: Quest Roster, and Current Quests with its tabs Accepted and Dispatched.
enum class QuestList : uint8_t { none, roster, current };

inline uint32_t pub_room(const viewer_shop::Ram& ram) {
    uint32_t room = 0;
    const bool can_read = viewer_parts::each(ram, [&](uint32_t object, uint32_t kind) {
        if (kind == 0x020f8434u && !room && ram.ok(object, 0xd8)) {
            room = object;
        }
    });
    return can_read ? room : 0;
}

inline QuestList quest_list(const uint8_t* ram) {
    const viewer_shop::Ram memory{ram};
    constexpr uint32_t list_widget = 0x021383fc;
    constexpr uint32_t kind_field = 0x84;
    const uint32_t room = pub_room(memory);
    const uint32_t list = room ? memory.u32(room + 0xd0) : 0;
    if (!list || list % 4 != 0 || !memory.ok(list, kind_field + 4) || memory.u32(list) != list_widget) {
        return QuestList::none;
    }
    const uint32_t kind = memory.u32(list + kind_field) & 0xffu;
    return kind == 1 ? QuestList::roster : kind == 2 ? QuestList::current : QuestList::none;
}

inline QuestPage quest_page(const uint8_t* ram) {
    const viewer_shop::Ram memory{ram};
    const uint32_t room = pub_room(memory);
    if (!room) {
        return QuestPage::none;
    }
    if (quest_list(ram) != QuestList::none) {
        return QuestPage::list;
    }
    const bool is_quest = viewer_pub_notice::subject_of(memory, memory.u32(room + 0xd4)) ==
                          viewer_pub_notice::Subject::quest;
    return is_quest ? QuestPage::notice : QuestPage::none;
}

// The Pub's menu and speech have left the screen and a page is about to open: the room is at step 7 (+0x7C: 7 leaves
// the menu, 8 opens a page, 9 shows it) and its speech (+0xC8, handler 0x020F68B4) is over: step 13 at +0x80, or gone.
// On a first visit that is four pictures before the page opens, on a later one a single picture, and there the page's
// first pixels come right after it: asking when it opens would be one picture late. Which page it will be is not known
// yet.
inline bool is_page_coming(const uint8_t* ram) {
    const viewer_shop::Ram memory{ram};
    const uint32_t room = pub_room(memory);
    if (!room || memory.u32(room + 0x7c) != 7) {
        return false;
    }
    const uint32_t speech = memory.u32(room + 0xc8);
    return !speech || (speech % 4 == 0 && memory.ok(speech, 0x84) && memory.u32(speech) == 0x020f68b4 &&
                       memory.u32(speech + 0x80) == 13);
}

// Where the quest list stands. Its panel and the bar with the tabs over it are one part and share its way: away, the
// panel is 160 rows too low and the bar 32 rows too high (each picture of eight ways in and out, English, French and
// Spanish). The Pub's other lists have the same part, and the same frame on the screen; quest_page() tells them apart.
// No word and no colour is asked. The headings are wider in French and Spanish, so a list known by the places of the
// English words was never found there.
struct Board {
    bool on = false;
    bool rest = false;
    int panel_rows_to_go = 0;
    int bar_rows_to_go = 0;
    QuestList list = QuestList::none;
    int tab = -1; // the lit one, counted from the left; -1: not known
}; // rows to go: the panel up, the bar down

inline Board read_board(const uint8_t* ram) {
    if (quest_page(ram) != QuestPage::list) {
        return {};
    }
    const auto part = viewer_parts::find({ram}, 0x02136af8u);
    if (!part.up) {
        return {};
    }
    return {true, part.rest, viewer_parts::rows_to_go(part.way, 160), viewer_parts::rows_to_go(part.way, 32),
            quest_list(ram), dev_quest_numbers::read_pub_tab({ram})};
}

// The kinds of this page's parts in game memory (dev_page_parts.hpp). The Clan Menu opens the same page for a quest of
// its lists and for an article (dev_clan_quest_text.hpp).
constexpr uint32_t notice_page_part = 0x0213cc28u;
constexpr uint32_t notice_header_part = 0x0213921cu;
constexpr uint32_t notice_text_part = 0x0213b45cu;

// Rows from where a part starts to its place: the header comes from above, the text from below.
constexpr int notice_header_travel = 40;
constexpr int notice_text_travel = 144;

struct NoticeParts {
    // where they are on the DS screen; "on" is false while they are not there
    Offset header;
    Offset text;

    bool rest() const { return header.rest() && text.rest(); }

    // At the beginning of its way the header is still above the screen; of the text the first rows are there at once.
    bool shown() const { return text.on || (header.on && header.dy > -notice_header_travel); }
};

// Where the page's parts are, from game memory: the same in every language and whatever lies behind them. We used to
// look for the ends of the header's lines in the picture, and lost a French header for the first two pictures of its
// way in and the last two of its way out. For Dispatch the game takes the text off in one picture and leaves the
// header.
inline NoticeParts find_notice_parts(const viewer_parts::Ram& ram) {
    const viewer_parts::Part header = viewer_parts::find(ram, notice_header_part);
    const viewer_parts::Part text = viewer_parts::find(ram, notice_text_part);
    NoticeParts parts;
    if (header.up && viewer_parts::draws_anything(ram, header.object)) {
        parts.header = {true, 0, -viewer_parts::rows_to_go(header.way, notice_header_travel)};
    }
    if (text.up && viewer_parts::draws_anything(ram, text.object)) {
        parts.text = {true, 0, viewer_parts::rows_to_go(text.way, notice_text_travel)};
    }
    return parts;
}

// Is any of the quest list or of a quest's text on the DS screen? A quest's header goes in and out like the list,
// its text in step. At the beginning of the way in (0) nothing of either is on the screen yet.
inline bool has_quest_parts(const uint8_t* ram) {
    for (const uint32_t kind : {0x02136af8u, notice_header_part}) {
        const auto part = viewer_parts::find({ram}, kind);
        if (part.up && part.way > 0) {
            return true;
        }
    }
    return false;
}

} // namespace viewer_pub_cards
