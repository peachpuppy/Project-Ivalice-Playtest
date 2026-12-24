// The numbers of the quests, notices and rumors in view (dev_quest_numbers.hpp), and the text that is found with them.
// Authored memory and an authored catalogue; nothing comes from a game.
#include "dev_window_clan.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

using namespace dev_quest_numbers;

static void check(bool value, int line) {
    if (!value) {
        std::fprintf(stderr, "Quest number check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(value) check((value), __LINE__)

constexpr uint32_t block = 0x02161be0;

struct Memory {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(viewer_shop::ram_size);

    void put(uint32_t address, uint32_t value, size_t size) {
        std::memcpy(bytes.data() + address - viewer_shop::ram_base, &value, size);
    }
    void open(uint32_t pointer, int page, int tab) {
        put(pointer, block, 4);
        put(block + block_page, static_cast<uint32_t>(page), 1);
        put(block + block_tab, static_cast<uint32_t>(tab), 1);
    }
    void list(int tab, uint32_t items, int count, int first_row) {
        const uint32_t record = block + block_records + static_cast<uint32_t>(tab) * record_bytes;
        put(record + record_count, static_cast<uint32_t>(count), 2);
        put(record + record_first_row, static_cast<uint32_t>(first_row), 2);
        put(record + record_items, items, 4);
    }
    viewer_shop::Ram view() const { return {bytes.data()}; }
};

static void test_pub_list() {
    Memory memory;
    CHECK(!read_pub_list(memory.view()).at(0).is_known());
    memory.open(pub_block_pointer, 1, 0);
    const uint32_t items = block + block_items;
    for (uint32_t i = 0; i < 10; ++i) memory.put(items + 2 * i, 489 - i, 2);
    memory.list(0, items, 10, 0);
    const ListInView top = read_pub_list(memory.view());
    CHECK(top.kind == Kind::quest);
    for (int row = 0; row < rows_in_view; ++row) CHECK(top.at(row).number == 489 - row);
    CHECK(!top.at(-1).is_known() && !top.at(rows_in_view).is_known());

    memory.list(0, items, 10, 3); // scrolled to the end
    CHECK(read_pub_list(memory.view()).at(0).number == 486 && read_pub_list(memory.view()).at(6).number == 480);

    // The second tab has a record and numbers of its own. Two entries fill two rows.
    memory.put(items + 20, 326, 2);
    memory.put(items + 22, 58, 2);
    memory.list(1, items + 20, 2, 0);
    memory.put(block + block_tab, 1, 1);
    const ListInView second = read_pub_list(memory.view());
    CHECK(second.at(0).number == 326 && second.at(1).number == 58 && !second.at(2).is_known());
}

static void test_clan_lists() {
    const uint32_t items = block + block_items;
    Memory memory;
    memory.open(clan_block_pointer, clan_page_quests, 0);
    memory.put(items, 0x0102, 2);
    memory.list(0, items, 1, 0);
    const Listed only_quest = read_clan_list(memory.view()).at(0);
    CHECK(only_quest.number == 0x0102 && only_quest.kind == Kind::quest);
    CHECK(!read_pub_list(memory.view()).at(0).is_known());

    memory.open(clan_block_pointer, clan_page_primer, 0); // one byte for each
    memory.list(0, items, 2, 0);
    ListInView primer = read_clan_list(memory.view());
    CHECK(primer.at(0).number == 2 && primer.at(1).number == 1 && primer.at(0).kind == Kind::notice);
    memory.open(clan_block_pointer, clan_page_primer, 1);
    memory.list(1, items, 2, 0);
    CHECK(read_clan_list(memory.view()).at(1).kind == Kind::rumor);

    for (int other_page : {1, 4, 5, 6}) { // Quest Report, Loot, Privileges and Laws leave the old numbers behind
        memory.open(clan_block_pointer, other_page, 0);
        CHECK(!read_clan_list(memory.view()).at(0).is_known());
    }
}

static void test_unexpected_memory() {
    CHECK(!read_pub_list({}).at(0).is_known());
    const uint32_t items = block + block_items;
    Memory memory;
    memory.open(pub_block_pointer, 1, 0);
    memory.list(0, items, 2, 0);
    CHECK(read_pub_list(memory.view()).at(0).is_known());
    for (const uint32_t wrong : {0u, 0x02000000u, block, block + block_records, 0xffffffffu}) {
        memory.list(0, wrong, 2, 0);
        CHECK(!read_pub_list(memory.view()).at(0).is_known());
    }
    memory.list(0, items, 0xffff, 0);
    CHECK(!read_pub_list(memory.view()).at(0).is_known());
    memory.list(0, items, 2, 0);
    memory.put(block + block_tab, 200, 1);
    CHECK(!read_pub_list(memory.view()).at(0).is_known());
    memory.put(block + block_tab, 0, 1);
    for (const uint32_t wrong : {2u, block + 2, 0x023ffff0u}) {
        memory.put(pub_block_pointer, wrong, 4);
        CHECK(!read_pub_list(memory.view()).at(0).is_known());
    }
}

struct Record {
    int flags;
    uint8_t key;
    int number;
    std::string body;
};

static bool load(viewer_clan::QuestCatalog& catalog, int version, const std::vector<Record>& records) {
    std::string file = "IVQC";
    const auto half_word = [&](size_t value) {
        file += static_cast<char>(value & 255);
        file += static_cast<char>(value >> 8);
    };
    half_word(static_cast<size_t>(version));
    half_word(records.size());
    for (const Record& record : records) {
        file += static_cast<char>(record.flags);
        file += static_cast<char>(record.key);
        file += std::string(7, '\0');
        if (version >= 3) half_word(static_cast<size_t>(record.number));
        half_word(1);
        half_word(record.body.size());
        file += 't' + record.body;
    }
    const auto path = std::filesystem::temp_directory_path() / "ivalice-quest-number-test.bin";
    std::ofstream(path, std::ios::binary) << file;
    const bool loaded = catalog.load(path.string().c_str());
    std::filesystem::remove(path);
    return loaded;
}

static void test_text_by_number() {
    viewer_clan::QuestCatalog catalog;
    constexpr uint64_t shared = 5, single = 6;
    // Flags: 1 a notice or a rumor, 2 the text is not complete, 4 a rumor.
    const std::vector<Record> records{{0, 5, 40, "first"}, {0, 5, 300, "second"}, {0, 6, 41, "alone"},
                                      {1, 5, 40, "notice"}, {5, 5, 40, "rumor"}};
    CHECK(load(catalog, 3, records));
    const auto body = [&](bool primer, uint64_t key, Listed listed) {
        const auto* entry = catalog.lookup(primer, key, listed);
        return entry ? entry->body : std::string("none");
    };
    CHECK(body(false, shared, {Kind::quest, 40}) == "first" && body(false, shared, {Kind::quest, 300}) == "second");
    CHECK(body(true, shared, {Kind::notice, 40}) == "notice" && body(true, shared, {Kind::rumor, 40}) == "rumor");
    CHECK(body(false, shared, {}) == "none");
    // A number that does not fit the title is not believed: only a title that is unique has a text then.
    CHECK(body(false, shared, {Kind::quest, 41}) == "none" && body(false, single, {Kind::quest, 300}) == "alone");

    // Files of earlier versions have no numbers.
    CHECK(load(catalog, 2, {records[0], records[1], records[2]}));
    CHECK(body(false, shared, {Kind::quest, 40}) == "none" && body(false, single, {Kind::quest, 41}) == "alone");
    CHECK(!load(catalog, 2, {{4, 5, 0, "x"}}) && !load(catalog, 3, {{8, 5, 0, "x"}}));
    CHECK(load(catalog, 4, records) && !load(catalog, 5, records));
}

static void test_clan_name() {
    using namespace dev_clan_name;
    Memory memory;
    CHECK(read({}).empty() && read(memory.view()).empty());
    const std::string longest(name_bytes - 1, 24);
    for (const std::string& name : {std::string("\x13\x1c\x22"), std::string(9, 24), longest}) {
        for (uint32_t i = 0; i < name_bytes; ++i) {
            memory.put(name_address + i, i < name.size() ? static_cast<uint8_t>(name[i]) : 0u, 1);
        }
        CHECK(read(memory.view()) == name);
    }
    memory.put(name_address + name_bytes - 1, 24, 1); // no end
    CHECK(read(memory.view()).empty());
    memory.put(name_address + 2, 0, 1);
    memory.put(name_address + 1, 0xca, 1); // an instruction, not a letter
    CHECK(read(memory.view()).empty());

    const std::string text = "Clan \xfe, to \xfe!";
    CHECK(put_into(text, "Gully").words == "Clan Gully, to Gully!" && put_into(text, "Gully").is_whole);
    CHECK(put_into(text, "").words == "Clan " && !put_into(text, "").is_whole);
    CHECK(put_into("Clan", "").words == "Clan" && put_into("Clan", "").is_whole);
}

int main() {
    test_clan_name();
    test_pub_list();
    test_clan_lists();
    test_unexpected_memory();
    test_text_by_number();
    std::puts("dev_quest_numbers: PASS");
}
