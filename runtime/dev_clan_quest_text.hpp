#pragma once
// The whole text of a quest or of an article. A opens it in the Quest List, the Quest Report and the Clan Primer.
//
// It is the page that the Pub opens for a quest, with the same parts in game memory, so it is drawn by the Pub's
// draw_notice() (dev_pub_open_quest.hpp), here over the paper of the Clan Menu. Its header comes in from above and its
// text from below; how far they are is read from memory too.
// A clan trial needs the clan's talents, which the DS has on the upper screen: it gets the Pub's page for trials
// instead (dev_pub_trials.hpp).
// Called by viewer_clan_transition::State.
#include "dev_pub_cards.hpp"
#include "dev_pub_trials.hpp"

namespace viewer_quest_text {
using viewer_pub_cards::NoticeHeader;
using viewer_pub_cards::Offset;

// PAGE 1/4: only a quest has pages, an article has none.
constexpr uint32_t page_number_part = 0x0213be30u;

struct QuestText {
    bool open = false;
    NoticeHeader kind = NoticeHeader::quest;
    Offset header, text; // where they are on the DS screen; "on" is false while they are not there
    bool is_trial = false;
};

// The number of the quest is where the Pub's notices have it, whatever list it was opened from: measured for Accepted
// (kind 4), Dispatched (5) and the Quest Report (9).
inline bool is_trial(const viewer_parts::Ram& ram, uint32_t notice) {
    using namespace viewer_pub_notice;
    if (!ram.ok(notice, kind_field + 4)) return false;
    const uint32_t number = ram.u32(notice + kind_field) >> 16;
    return subject_of_record(ram, number) == Subject::trial;
}

inline QuestText read(const viewer_parts::Ram& ram) {
    // In the Pub the same page belongs to viewer_pub_cards.
    const viewer_parts::Part page = viewer_parts::find(ram, viewer_pub_cards::notice_page_part);
    if (!page.up || viewer_pub_cards::pub_room(ram)) return {};

    const bool has_pages = viewer_parts::has_part(ram, page_number_part);
    const viewer_pub_cards::NoticeParts parts = viewer_pub_cards::find_notice_parts(ram);
    return {true, has_pages ? NoticeHeader::quest : NoticeHeader::article, parts.header, parts.text,
            has_pages && is_trial(ram, page.object)};
}

// How bright the page is, 0 to 256, while the game fades the screen. This place of the header has neither tab nor word.
inline int light_of(const uint32_t* lower) {
    constexpr int band_x = 130, band_y = 9, band_red = 0x4d;
    const int red = lower[band_y * 256 + band_x] >> 16 & 255;
    return std::min(256, (red * 256 + band_red / 2) / band_red);
}

// Draws the page over `canvas`, which has the paper already.
inline void draw(const uint32_t* lower, const QuestText& text, std::vector<uint32_t>& canvas, viewer_clan::Layout& hits) {
    std::vector<uint32_t> page;
    viewer_pub_cards::draw_notice({lower}, page, hits, text.header, text.text, text.kind);
    for (size_t i = 0; i < page.size(); ++i) {
        if (page[i] != viewer_pub_cards::clear) canvas[i] = page[i];
    }
}

} // namespace viewer_quest_text
