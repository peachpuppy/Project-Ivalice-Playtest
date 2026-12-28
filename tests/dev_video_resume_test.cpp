#include "dev_video_resume.hpp"
#include "dev_job_resume.hpp"
#include "dev_sort_resume.hpp"
#include "dev_dispatch_resume.hpp"

#include <cstdio>
#include <cstdlib>

static void check(bool ok) {
    if (!ok) {
        std::fprintf(stderr, "video resume mismatch\n");
        std::exit(1);
    }
}

static void check_picture(unsigned width) {
    using namespace video_resume;
    const unsigned margin = (width - columns) / 2;
    std::vector<uint32_t> original(width * rows);
    std::vector<uint32_t> native(columns * rows);
    for (unsigned i = 0; i < original.size(); ++i) {
        original[i] = i + 1;
    }
    for (unsigned y = 0; y < rows; ++y) {
        std::copy_n(original.data() + width * y + margin, columns, native.data() + columns * y);
    }

    const auto saved = save(original, width, 7);
    const size_t bytes = saved.size() * sizeof(uint32_t);
    check(bytes > 0 && bytes < original.size() * sizeof(uint32_t));
    std::vector<unsigned char> section(bytes + 1);
    std::memcpy(section.data() + 1, saved.data(), bytes);
    Sides sides;
    sides.load(section.data() + 1, bytes, width);
    std::vector<uint32_t> picture(width * rows, 0xff123456);
    sides.draw(native.data(), width, picture);
    check(picture == original && sides.hud() == 7);
    const auto stable = save(original, width, 7 | settled_queue);
    check(stable.size() == saved.size());
    sides.load(stable.data(), bytes, width);
    check(sides.hud() == 7 && sides.has_settled_queue());
    sides.load(saved.data(), bytes, width);
    check(sides.hud() == 7 && !sides.has_settled_queue());
    for (uint32_t strip : {area_strip, world_strip}) {
        const auto map = save(original, width, 7 | with_panel_row(strip, 137));
        sides.load(map.data(), bytes, width);
        check(sides.hud() == 7 && sides.settled_map() == strip && !sides.has_settled_queue());
        check(sides.panel_top() == (strip == area_strip ? 137 : -1));
        sides.draw(native.data(), width, picture);
        check(picture == original);
    }
    check(!with_panel_row(area_strip, -1) && !with_panel_row(area_strip, rows));
    for (uint32_t invalid : {7u | area_strip, 7u | map_strips, 7u | world_strip | settled_queue,
                             7u | area_strip | (193u << row_shift), 7u | (1u << row_shift)}) {
        const auto bad = save(original, width, invalid);
        sides.load(bad.data(), bytes, width);
        check(sides.data.empty() && !sides.settled_map());
    }
    const auto missing_geometry = save(original, width, settled_queue);
    sides.load(missing_geometry.data(), bytes, width);
    check(sides.data.empty() && !sides.has_settled_queue());
    sides.load(saved.data(), bytes, width);
    native[13] = 0xabc123;
    sides.draw(native.data(), width, picture);
    check(picture[margin + 13] == native[13]);

    // Loading an old state immediately after a new one must not reuse the new state's edges.
    sides.load(nullptr, 0, width);
    check(sides.hud() == 0);
    sides.draw(native.data(), width, picture);
    for (unsigned y = 0; y < rows; ++y) {
        const auto* row = picture.data() + y * width;
        check(row[0] == native[y * columns]);
        check(row[width - 1] == native[(y + 1) * columns - 1]);
        check(std::equal(row + margin, row + margin + columns, native.data() + y * columns));
    }
    sides.load(saved.data(), bytes - 1, width);
    check(sides.data.empty());
    for (unsigned word = 0; word < header_words; ++word) {
        auto bad = saved;
        bad[word] ^= 16;
        sides.load(bad.data(), bytes, width);
        check(sides.data.empty());
    }
}

// The optional JOB1 and SRT1 sections must leave the original side pixels and HUD flags intact.
constexpr uint64_t saved_frame = 12;

template<class Hint, class Words>
static void check_tail(Hint& hint, uint32_t marker, const Words& expected) {
    constexpr unsigned width = 258; // one saved column on either side
    constexpr uint32_t flags = 7 | video_resume::settled_queue;
    const std::vector<uint32_t> picture(width * video_resume::rows, 0xff356892);
    const auto edges = video_resume::save(picture, width, flags);
    const size_t edge_bytes = edges.size() * sizeof(uint32_t);
    std::vector<uint32_t> section;
    hint.append(section, saved_frame);
    check(section.empty());
    section = edges;
    hint.append(section, saved_frame + 1);
    check(section == edges);
    hint.append(section, saved_frame);
    check(section.size() == edges.size() + 1 + expected.size());
    check(section[edges.size()] == marker);
    check(std::equal(expected.begin(), expected.end(), section.data() + edges.size() + 1));

    // The enclosing snapshot can place the section at an odd byte offset.
    const size_t bytes = section.size() * sizeof(uint32_t);
    std::vector<unsigned char> storage(bytes + 2);
    auto* start = storage.data() + 1;
    std::memcpy(start, section.data(), bytes);
    const size_t remaining = hint.read(start, bytes, edge_bytes, saved_frame);
    check(remaining == edge_bytes && hint.loaded == saved_frame);
    video_resume::Sides sides;
    sides.load(start, remaining, width);
    check(sides.data == edges && sides.hud() == 7 && sides.has_settled_queue());

    // Start each rejection with a live hint. Old or invalid data must discard it.
    const auto reject = [&](size_t size) {
        auto prior = hint;
        check(prior.read(start, size, edge_bytes, saved_frame) == size);
        check(prior.loaded == 0);
    };
    reject(edge_bytes);
    reject(bytes - 1);
    reject(bytes + 1);
    start[edge_bytes] ^= 1;
    reject(bytes);
}

struct JobTracker {
    unsigned leaves = 0;
    unsigned updates = 0;
    unsigned restores = 0;
    uint32_t menu_slot = 0;
    void restore_unit_menu(uint32_t slot, const uint32_t*, const uint8_t*) { menu_slot = slot; }
    void restore_equipment_hint(uint32_t slot, const std::array<uint32_t, 4>&, viewer_shop::IconMemory*) { menu_slot = slot; }
    job_resume::Page page{};

    void leave() { ++leaves; }
    void update(const uint32_t*, const uint32_t*, const uint8_t*) { ++updates; }
    void restore_prior_job(const job_resume::Page& saved, const uint32_t*, const uint8_t*) {
        check(leaves == 1 && updates == 1);
        ++restores;
        page = saved;
    }
};

struct ItemTracker {
    unsigned restores = 0;
    std::vector<uint32_t> list;

    void restore_sort_list(std::vector<uint32_t>& saved, const uint8_t*, const uint32_t*) {
        ++restores;
        list.swap(saved);
    }
};

// Warm loads see the saved frame. Cold loads can start one frame later. Neither gets a second use.
static void check_menu_hints() {
    job_resume::Page page{};
    static_assert(page.size() == 18);
    for (unsigned i = 0; i < page.size(); ++i) {
        page[i] = i + 1;
    }
    job_resume::Transition job;
    job.page = page;
    job.observed = saved_frame;
    check_tail(job, 0x31424f4au, page); // JOB1
    check(job.page == page && job.observed == 0);

    std::vector<uint32_t> list(1 + video_resume::columns * video_resume::rows);
    list.front() = 42; // selected item
    for (unsigned i = 1; i < list.size(); ++i) {
        list[i] = 0xff000000u | i;
    }
    sort_resume::Prompt prompt;
    prompt.list = list;
    prompt.shown = saved_frame;
    check_tail(prompt, 0x31545253u, list); // SRT1
    check(prompt.list == list && prompt.shown == 0);

    for (uint64_t frame : {saved_frame - 1, saved_frame, saved_frame + 1, saved_frame + 2}) {
        const unsigned uses = frame == saved_frame || frame == saved_frame + 1 ? 1u : 0u;
        job_resume::transition = job;
        JobTracker tracker;
        auto loaded = prompt;
        ItemTracker items;
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            job_resume::update(tracker, nullptr, nullptr, nullptr, frame);
            loaded.restore(items, nullptr, nullptr, frame);
            check(tracker.restores == uses && tracker.leaves == uses && tracker.updates == attempt + 1);
            check(items.restores == uses && !loaded.loaded && loaded.list.empty());
        }
        if (uses) {
            check(tracker.page == page && items.list == list);
        }
    }
}

// A completed Jobs card can have a different center from the game's own lower screen.
static void check_job_picture(unsigned width) {
    constexpr int card = 1;
    constexpr int shifted = card | (1 << 8); // a packed request with room for a taller panel
    constexpr size_t page_words = 19; // tag and 18 page values
    constexpr size_t pixels = video_resume::columns * video_resume::rows;
    std::vector<uint32_t> wide(width * video_resume::rows);
    for (unsigned i = 0; i < wide.size(); ++i) wide[i] = 0xff000000u | i;
    const auto edges = video_resume::save(wide, width, 7);
    const size_t edge_bytes = edges.size() * sizeof(uint32_t);
    job_resume::Transition saved;
    saved.observed = saved_frame;
    saved.page.front() = 3;
    saved.page.back() = 67;

    auto legacy = edges;
    saved.append(legacy, saved_frame);
    check(legacy.size() == edges.size() + page_words && legacy[edges.size()] == job_resume::tag);
    for (int mode : {0, 2, 3, shifted}) {
        auto ordinary = edges;
        saved.record_request(saved_frame, mode);
        saved.append(ordinary, saved_frame, card, wide, width);
        check(ordinary == legacy);
        ordinary = edges;
        saved.record_request(saved_frame, card);
        saved.append(ordinary, saved_frame, mode, wide, width);
        check(ordinary == legacy);
    }
    auto wrong_frame = edges;
    saved.record_request(saved_frame - 1, card);
    saved.append(wrong_frame, saved_frame, card, wide, width);
    check(wrong_frame == legacy);

    auto incomplete = edges;
    saved.record_request(saved_frame, card);
    saved.append(incomplete, saved_frame, card, {}, width);
    check(incomplete == legacy);

    auto section = edges;
    saved.record_request(saved_frame, card);
    saved.append(section, saved_frame, card, wide, width);
    check(section.size() == edges.size() + page_words + pixels);
    check(section[edges.size()] == 0x32424f4au); // JOB2
    check(std::equal(saved.page.begin(), saved.page.end(), section.data() + edges.size() + 1));
    const size_t bytes = section.size() * sizeof(uint32_t);
    std::vector<unsigned char> storage(bytes + 2);
    auto* start = storage.data() + 1;
    std::memcpy(start, section.data(), bytes);

    job_resume::Transition loaded;
    check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
    check(loaded.page == saved.page && loaded.loaded == saved_frame);
    video_resume::Sides sides;
    sides.load(start, edge_bytes, width);
    check(sides.data == edges && sides.hud() == 7);
    const std::vector<uint32_t> native(pixels, 0x112233);
    std::vector<uint32_t> picture;
    sides.draw(native.data(), width, picture);
    const auto original = picture;
    check(original != wide && loaded.take_request() && !loaded.take_request());
    check(loaded.draw_center(saved_frame, picture, width) && picture == wide);
    picture = original;
    check(!loaded.draw_center(saved_frame, picture, width) && picture == original);

    job_resume::Transition menu;
    menu.observed = saved_frame;
    menu.menu_slot = 7;
    menu.record_request(saved_frame, card);
    auto commands = edges;
    menu.append(commands, saved_frame, card, wide, width);
    check(commands == edges);
    std::vector<uint32_t> floor(job_resume::MenuBackground::pixels, 0x123456);
    menu.append(commands, saved_frame, card, wide, width, floor.data());
    if (width > roster_floor::width) {
        check(commands == edges);
    } else {
        const size_t command_bytes = commands.size() * sizeof(uint32_t);
        check(commands.size() == edges.size() + 2 + floor.size());
        check(loaded.read(commands.data(), command_bytes, edge_bytes, saved_frame) == edge_bytes);
        check(loaded.menu_slot == 7 && loaded.take_request() && loaded.background.draw(saved_frame, width, picture));
        check(picture == wide);
        check(loaded.background.scene.front() == floor.front());
        job_resume::transition = loaded;
        JobTracker tracker;
        job_resume::update(tracker, nullptr, nullptr, nullptr, saved_frame);
        check(tracker.menu_slot == 7 && tracker.restores == 0);
        check(job_resume::transition.background.ready(saved_frame + 1, width));
        check(!job_resume::transition.background.ready(saved_frame + 2, width));
        check(!job_resume::transition.background.ready(saved_frame, width + 2));
        job_resume::transition = {};
        commands[edges.size() + 1] = 33;
        check(loaded.read(commands.data(), command_bytes, edge_bytes, saved_frame) == command_bytes);
        check(!loaded.loaded && !loaded.take_request());

        menu.slot_help = true;
        menu.help_hint = {1, 2, 3, 4};
        auto help = edges;
        menu.append(help, saved_frame, card, wide, width, floor.data());
        check(help == edges);
        std::vector<uint32_t> rows(job_resume::center_pixels, 0x11223344);
        menu.append(help, saved_frame, card, wide, width, floor.data(), &rows);
        const size_t help_bytes = help.size() * sizeof(uint32_t);
        check(help_bytes == command_bytes + sizeof(menu.help_hint) + job_resume::covered_pixels * sizeof(uint32_t));
        check(loaded.read(help.data(), help_bytes, edge_bytes, saved_frame) == edge_bytes);
        check(loaded.help_hint == menu.help_hint);
        check(loaded.slot_help && loaded.background.under_help.size() == rows.size());
        const auto part = job_resume::covered;
        check(loaded.background.under_help[part.y * 256 + part.x] == rows.front());
        check(loaded.background.under_help[part.y * 256 + part.x - 1] == 0);
        check(loaded.read(help.data(), command_bytes, edge_bytes, saved_frame) == command_bytes);
        check(!loaded.loaded && loaded.background.under_help.empty());
    }
    picture = original;

    check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
    check(loaded.take_request());
    check(!loaded.draw_center(saved_frame + 1, picture, width) && picture == original);
    check(!loaded.draw_center(saved_frame, picture, width));
    check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
    check(!loaded.draw_center(saved_frame, picture, width + 2) && picture == original);
    check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
    loaded.finish_update();
    check(!loaded.take_request() && !loaded.draw_center(saved_frame, picture, width));

    check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
    check(loaded.read(legacy.data(), legacy.size() * sizeof(uint32_t), edge_bytes, saved_frame) == edge_bytes);
    check(loaded.page == saved.page && !loaded.take_request() && !loaded.draw_center(saved_frame, picture, width));
    for (size_t size : {bytes - 1, bytes + 1, edge_bytes + page_words * sizeof(uint32_t)}) {
        check(loaded.read(start, bytes, edge_bytes, saved_frame) == edge_bytes);
        check(loaded.read(start, size, edge_bytes, saved_frame) == size);
        check(!loaded.loaded && !loaded.take_request() && !loaded.draw_center(saved_frame, picture, width));
    }
    auto wrong_slot = section;
    wrong_slot[edges.size() + 1] = 0;
    check(loaded.read(wrong_slot.data(), bytes, edge_bytes, saved_frame) == bytes && !loaded.loaded);
    start[edge_bytes] ^= 1;
    check(loaded.read(start, bytes, edge_bytes, saved_frame) == bytes && !loaded.loaded);
}

// A held Dispatch overview can stand alone or follow the side columns of a wide picture.
static void check_dispatch_overview(bool with_edges) {
    constexpr unsigned width = 258;
    const std::vector<uint32_t> wide(width * video_resume::rows, 0x123456);
    const auto edges = video_resume::save(wide, width, 7);
    const size_t edge_bytes = edges.size() * sizeof(uint32_t);
    const size_t prefix = with_edges ? edge_bytes : 0;
    std::vector<uint32_t> section;
    if (with_edges) {
        section = edges;
    }

    dispatch_resume::Overview saved;
    std::vector<uint32_t> picture(dispatch_resume::pixels, 0xa57b42);
    saved.remember(picture, 1, saved_frame - 1);
    picture.back() = 0x132543; // a button still fading in
    saved.remember(picture, 2, saved_frame);
    saved.append(section, saved_frame - 1);
    check(section.size() * sizeof(uint32_t) == prefix);
    saved.append(section, saved_frame);
    check(section.size() == prefix / sizeof(uint32_t) + 2 + picture.size());

    const size_t bytes = section.size() * sizeof(uint32_t);
    std::vector<unsigned char> storage(bytes + 2);
    auto* start = storage.data() + 1;
    std::memcpy(start, section.data(), bytes);
    dispatch_resume::Overview hint;
    for (uint64_t first : {saved_frame, saved_frame + 1}) {
        check(hint.read(start, bytes, edge_bytes, saved_frame) == prefix);
        if (with_edges) {
            video_resume::Sides sides;
            sides.load(start, prefix, width);
            check(sides.data == edges);
        }
        std::vector<uint32_t> target{123};
        check(hint.loaded == saved_frame && hint.take(target, first) == 2 && target == picture);
        target.clear();
        check(!hint.take(target, first) && target.empty());
    }
    check(hint.read(start, bytes, edge_bytes, saved_frame) == prefix);
    check(hint.read(start, bytes - 1, edge_bytes, saved_frame) == bytes - 1 && !hint.loaded);
    check(hint.read(start, bytes + 1, edge_bytes, saved_frame) == bytes + 1 && !hint.loaded);
    start[prefix] ^= 1;
    check(hint.read(start, bytes, edge_bytes, saved_frame) == bytes && !hint.loaded);
}

// Loading must not extend the hold or leave it pending for a later visit.
static void check_dispatch_expiry() {
    using namespace dispatch_resume;
    Overview hint;
    const std::vector<uint32_t> picture(pixels, 0x314159);
    std::vector<uint32_t> section;
    hint.remember(picture, max_hold, saved_frame);
    hint.append(section, saved_frame);
    check(section.size() == 2 + pixels && section[0] == tag);
    const size_t bytes = section.size() * sizeof(uint32_t);
    const auto load = [&] { return hint.read(section.data(), bytes, 0, saved_frame); };
    std::vector<uint32_t> target;
    check(load() == 0 && hint.take(target, saved_frame) == max_hold && target == picture);
    target.clear();
    for (uint64_t late : {saved_frame - 1, saved_frame + 2}) {
        check(load() == 0 && !hint.take(target, late));
        check(!hint.take(target, saved_frame) && target.empty());
    }
    for (int count : {0, max_hold + 1}) {
        section[1] = static_cast<uint32_t>(count);
        check(load() == bytes && !hint.loaded);
        hint.remember(picture, 1, saved_frame);
        hint.remember(picture, count, saved_frame);
        std::vector<uint32_t> empty;
        hint.append(empty, saved_frame);
        check(empty.empty());
    }
}

int main() {
    check_dispatch_overview(false);
    check_dispatch_overview(true);
    check_dispatch_expiry();
    check_menu_hints();
    for (unsigned width : {258u, 342u, 448u}) {
        check_picture(width);
        check_job_picture(width);
    }
    check(video_resume::save({}, 256, 0).empty());
    check(video_resume::save({}, 342, 0).empty());
    check(!video_resume::valid_width(343) && !video_resume::valid_width(450));
    std::puts("video resume checks passed");
}
