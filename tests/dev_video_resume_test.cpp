#include "dev_video_resume.hpp"
#include "dev_job_resume.hpp"
#include "dev_sort_resume.hpp"
#include "dev_battle_unit_resume.hpp"
#include "dev_dispatch_resume.hpp"
#include "dev_page_resume.hpp"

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
    for (uint32_t strip : {area_strip, world_strip, menu_button, world_menu_button}) {
        const auto map = save(original, width, 7 | with_panel_row(strip, 137));
        sides.load(map.data(), bytes, width);
        check(sides.hud() == 7 && sides.settled_map() == strip && !sides.has_settled_queue());
        check(sides.panel_top() == (strip == area_strip ? 137 : -1));
        sides.draw(native.data(), width, picture);
        check(picture == original);
    }
    check(!with_panel_row(area_strip, -1) && !with_panel_row(area_strip, rows));
    for (uint32_t invalid : {7u | area_strip, 7u | map_strips, 7u | menu_button | world_menu_button,
                             7u | world_strip | settled_queue,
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
    bool active = true;
    unsigned leaves = 0;
    unsigned updates = 0;
    unsigned restores = 0;
    uint32_t menu_slot = 0;
    void restore_unit_menu(uint32_t slot, const uint32_t*, const uint8_t*) { menu_slot = slot; }
    void restore_equipment_hint(uint32_t slot, const std::array<uint32_t, 4>&, viewer_shop::IconMemory* = nullptr) { menu_slot = slot; }
    std::array<uint32_t, 4> save_page_values() const { return {}; }
    uint32_t stable_menu_slot(bool) const { return 0; }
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

// The first live crystal after an Equipment Help load must replace the saved pose, including its vacated pixels.
static void check_help_crystal(job_resume::MenuBackground& background, const std::vector<uint32_t>& wide) {
    constexpr unsigned crystal_x = 71, old_top = 88, new_top = 86, height = 23, columns = 12;
    constexpr uint32_t gold = 0xffcc44, floor_colour = 0xbbaa77;
    constexpr uint32_t texture = (1u << 20) | (2u << 23); // a 16 by 32 texture
    const dev_ui::Card pointer{crystal_x, new_top, crystal_x + columns - 1, new_top + height - 1};
    const unsigned width = background.width;
    const unsigned margin = (width - video_resume::columns) / 2;
    std::vector<uint32_t> lower(job_resume::center_pixels);
    for (unsigned y = 0; y < video_resume::rows; ++y) {
        std::copy_n(wide.data() + y * width + margin, video_resume::columns, lower.data() + y * video_resume::columns);
    }
    auto obscured = background;
    auto outside = background;
    outside.observe_pointer({-1, 80, 10, 102}, texture, lower.data());
    check(!outside.crystal.is_open());
    background.observe_pointer(pointer, 0, lower.data());
    check(!background.crystal.is_open() && !background.found_pointer);
    background.observe_pointer(pointer, texture, lower.data());
    check(background.crystal.is_open() == !background.under_help.empty());
    auto ambiguous = background;
    ambiguous.observe_pointer(pointer, texture, lower.data());
    check(!ambiguous.crystal.is_open());
    auto expected = wide;
    lower.front() = gold; // the rest of the original screen must stay hidden
    for (unsigned y = new_top; y < old_top + height; ++y) {
        for (unsigned x = crystal_x; x < crystal_x + columns; ++x) {
            const uint32_t pixel = y < new_top + height ? gold : floor_colour;
            lower[y * video_resume::columns + x] = pixel;
            expected[y * width + margin + x] = pixel;
        }
    }
    std::vector<uint32_t> picture(wide.size());
    const auto saved = background.frame;
    check(background.draw(saved, width, picture, lower.data()) && picture == wide);
    check(background.draw(saved + 1, width, picture) && picture == wide);
    check(background.draw(saved + 1, width, picture, lower.data()));
    check(picture == (background.under_help.empty() ? wide : expected));
    check(!background.draw(saved + 2, width, picture, lower.data()));
    obscured.observe_pointer(pointer, texture, lower.data());
    check(!obscured.crystal.is_open());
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
        check_help_crystal(loaded.background, wide);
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
        check_help_crystal(loaded.background, wide);
        const auto part = job_resume::covered;
        check(loaded.background.under_help[part.y * 256 + part.x] == rows.front());
        check(loaded.background.under_help[part.y * 256 + part.x - 1] == 0);
        check(loaded.read(help.data(), command_bytes, edge_bytes, saved_frame) == command_bytes);
        check(!loaded.loaded && loaded.background.under_help.empty());
        check(!loaded.background.crystal.is_open() && !loaded.background.found_pointer);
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

// Unit Info in a battle: the field without the game's windows stands there for the first two pictures after a load.
static void check_battle_field() {
    constexpr unsigned width = 342;
    const std::vector<uint32_t> field(width * video_resume::rows, 0x123456);
    const std::vector<uint32_t> with_windows(field.size(), 0x7d3420);
    const auto edges = video_resume::save(field, width, 7);
    const size_t edge_bytes = edges.size() * sizeof(uint32_t);
    auto section = edges;
    battle_unit_resume::field.append(section, field, width);
    const size_t bytes = section.size() * sizeof(uint32_t);
    check(bytes > edge_bytes + field.size() * sizeof(uint32_t));

    battle_unit_resume::Field loaded;
    check(loaded.read(section.data(), bytes, edge_bytes, saved_frame) == edge_bytes);
    for (uint64_t frame = saved_frame; frame < saved_frame + 4; ++frame) {
        auto picture = with_windows;
        const bool is_kept = frame < saved_frame + 2;
        check(loaded.draw(frame, width, picture) == is_kept);
        check(picture == (is_kept ? field : with_windows));
    }
    auto picture = with_windows;
    check(loaded.read(section.data(), edge_bytes, edge_bytes, saved_frame) == edge_bytes);
    check(!loaded.draw(saved_frame, width, picture)); // saved without Unit Info
    // Cut short, anywhere: each copy ends where the state does, so a memory checker sees a step beyond it.
    for (const size_t size : {edge_bytes - 1, edge_bytes + 1, edge_bytes + 3, edge_bytes + 4, bytes - 1}) {
        const auto* start = reinterpret_cast<const unsigned char*>(section.data());
        const std::vector<unsigned char> cut(start, start + size);
        check(loaded.read(cut.data(), size, edge_bytes, saved_frame) == size);
        check(!loaded.draw(saved_frame, width, picture));
    }
    // Two states in turn: each has its own field, and one without a page has none.
    auto other = edges;
    battle_unit_resume::field.append(other, with_windows, width);
    for (const auto* state : {&section, &other, &section}) {
        auto shown = std::vector<uint32_t>(field.size());
        check(loaded.read(state->data(), bytes, edge_bytes, saved_frame) == edge_bytes);
        check(loaded.draw(saved_frame, width, shown) && shown == (state == &section ? field : with_windows));
        check(loaded.read(edges.data(), edge_bytes, edge_bytes, saved_frame) == edge_bytes);
        check(!loaded.draw(saved_frame, width, shown));
    }
    // Damaged: another width, then another tag.
    section[1] += 2;
    check(loaded.read(section.data(), bytes, edge_bytes, saved_frame) == bytes);
    check(!loaded.draw(saved_frame, width, picture));
    section[1] -= 2;
    section[edges.size()] ^= 1;
    check(loaded.read(section.data(), bytes, edge_bytes, saved_frame) == bytes);
    check(!loaded.draw(saved_frame, width, picture) && picture == with_windows);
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

// The middle is saved only where it is not the game's own, stands behind every other part, and is used for one picture.
static void check_middle(unsigned width) {
    using video_resume::Middle;
    constexpr uint64_t frame = 700;
    const unsigned margin = (width - video_resume::columns) / 2;
    std::vector<uint32_t> native(Middle::pixels);
    std::vector<uint32_t> wide(size_t(width) * video_resume::rows, 5u);
    for (unsigned y = 0; y < video_resume::rows; ++y) {
        for (unsigned x = 0; x < video_resume::columns; ++x) {
            native[y * video_resume::columns + x] = wide[y * width + margin + x] = y * 1000 + x;
        }
    }
    const auto edges = video_resume::save(wide, width, 0);
    auto saved = edges;
    Middle::append(saved, wide, width, native.data(), 5, 0);
    check(saved == edges);
    Middle::append(saved, wide, width, native.data(), 0, 5); // the page opens with the next picture
    check(saved.size() * sizeof(uint32_t) == edges.size() * sizeof(uint32_t) + Middle::bytes);
    saved = edges;
    std::vector<uint32_t> none;

    wide[wide.size() - margin - 1] ^= 1; // the last pixel of the middle
    Middle::append(none, wide, width, native.data(), 5, 5);
    check(none.empty());
    saved.insert(saved.end(), {71u, 72u, 73u}); // the part of a page
    const size_t before = saved.size() * sizeof(uint32_t);
    Middle::append(saved, wide, width, native.data(), 5, 2);
    const size_t size = saved.size() * sizeof(uint32_t);
    const size_t edge_bytes = edges.size() * sizeof(uint32_t);
    check(size == before + Middle::bytes);

    Middle middle;
    check(middle.read(saved.data(), size, edge_bytes, frame) == before);
    check(middle.mode == 5 && middle.request == 2);
    std::vector<uint32_t> shown(wide.size(), 5u);
    check(!middle.draw(frame + 1, shown, width));
    check(middle.draw(frame, shown, width));
    check(shown == wide);
    check(!middle.draw(frame, none, width));

    check(middle.read(saved.data(), before, edge_bytes, frame) == before); // a state from before this part existed
    check(!middle.draw(frame, shown, width));
    saved[before / sizeof(uint32_t)] ^= 1;
    check(middle.read(saved.data(), size, edge_bytes, frame) == size);
    check(middle.read(nullptr, size, edge_bytes, frame) == size);
}

// Dispatch can have a clean board but no wide side strips. Loading it must not reuse the previous scene.
static void check_loaded_board() {
    using dispatch_resume::Board;
    constexpr uint64_t frame = 600;
    std::vector<uint32_t> scene;
    Board::save(scene, [](uint32_t*) { return 0; });
    check(scene.empty());
    Board::save(scene, [](uint32_t* pixels) {
        pixels[0] = 17;
        pixels[Board::pixel_count - 1] = 31;
        return 1;
    });
    Board::save(scene, [](uint32_t*) { return 0; });
    check(scene.size() * sizeof(uint32_t) == Board::byte_count);
    Board board;
    std::vector<uint32_t> output(Board::pixel_count);
    check(board.read(scene.data(), Board::byte_count, frame) == 0);
    check(!board.draw(output.data(), frame - 1));
    check(board.draw(output.data(), frame));
    check(output.front() == 17 && output.back() == 31);
    check(board.draw(output.data(), frame + 1));
    check(!board.draw(output.data(), frame + 2));
    check(board.read(scene.data(), Board::byte_count - 1, frame) == Board::byte_count - 1);
    check(!board.ready(frame));
    scene.front() ^= 1;
    check(board.read(scene.data(), Board::byte_count, frame) == Board::byte_count);
    check(!board.ready(frame));
}

// What the open page remembers is the last part, behind any other, and comes back once.
static void check_page_record() {
    using namespace page_resume;
    constexpr uint64_t frame = 300;
    for (const Words& before : {Words{}, Words{1, 2, 3}}) {
        auto record = page_resume::record;
        record.remember(Kind::clan_ledger, frame, {5});
        Words scene = before;
        record.append(scene, frame + 1);
        check(scene == before);
        record.append(scene, frame);
        const size_t bytes = scene.size() * sizeof(uint32_t);
        const size_t left = before.size() * sizeof(uint32_t);
        for (uint64_t later : {0u, 1u, 2u}) {
            auto loaded = page_resume::record;
            check(page_resume::floor.read(scene.data(), bytes, frame) == bytes); // that has another tag
            check(loaded.read(scene.data(), bytes, frame) == left);
            check(loaded.take(Kind::fitting_room, frame + later).empty());
            check(loaded.take(Kind::clan_ledger, frame + later) == (later < 2 ? Words{5} : Words{}));
            check(loaded.take(Kind::clan_ledger, frame + later).empty());
        }
        auto rejected = page_resume::record;
        check(rejected.read(scene.data(), bytes - 1, frame) == bytes - 1);
        scene[scene.size() - 2] = 1000; // more words than there are
        check(rejected.read(scene.data(), bytes, frame) == bytes);
        check(rejected.take(Kind::clan_ledger, frame).empty());
    }
}

int main() {
    check_page_record();
    check_loaded_board();
    check_dispatch_overview(false);
    check_dispatch_overview(true);
    check_dispatch_expiry();
    check_battle_field();
    check_menu_hints();
    for (unsigned width : {258u, 342u, 448u}) {
        check_picture(width);
        check_job_picture(width);
        check_middle(width);
    }
    check(video_resume::save({}, 256, 0).empty());
    check(video_resume::save({}, 342, 0).empty());
    check(!video_resume::valid_width(343) && !video_resume::valid_width(450));
    std::puts("video resume checks passed");
}
