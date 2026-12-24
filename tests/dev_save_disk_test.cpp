// The save while the disk refuses to be written (runtime/dev_save.cpp): the game goes on, the player is told, and as soon
// as the disk takes a write again the file has everything.
#include "../runtime/dev_save.cpp"

#include <fstream>
#include <initializer_list>
#include <iterator>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "save disk check failed, line %d\n", __LINE__); std::exit(1); } } while (0)

static uint64_t now = 0;

static void send(DevSave& save, std::initializer_list<uint8_t> bytes) {
    size_t left = bytes.size();
    for (const uint8_t byte : bytes) {
        uint8_t reply = 0;
        CHECK(transfer(&save, byte, --left == 0, &reply) == DEV_CARD_OK);
    }
}

// Writes one byte as the game does. The page reaches the file when the chip's writing time is over.
static void write_byte(DevSave& save, uint8_t page, uint8_t value) {
    constexpr uint8_t allow_writing = 6, write = 2;
    send(save, {allow_writing});
    send(save, {write, page, 0, value});
    now += 40000;
    CHECK(advance(&save, now) == DEV_CARD_OK);
}

static std::vector<uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int main() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "ivalice-save-disk-test.bin";
    std::filesystem::remove(path);
    DevSave* save = dev_save_create_file(path.string().c_str());
    CHECK(save);
    write_byte(*save, 0x10, 1);
    CHECK(!dev_save_take_failure(save));

    // A file that is open for reading only stands for the disk that refuses.
    FILE* const good_file = save->file;
    const std::filesystem::path other = path.string() + ".read-only";
    std::ofstream(other) << "x";
    save->file = std::fopen(other.string().c_str(), "rb");
    CHECK(save->file);
    write_byte(*save, 0x20, 2);
    CHECK(dev_save_take_failure(save) && !dev_save_take_failure(save)); // told once
    write_byte(*save, 0x30, 3);
    CHECK(dev_save_take_failure(save));

    std::fclose(save->file);
    save->file = good_file;
    write_byte(*save, 0x40, 4);
    CHECK(!dev_save_take_failure(save));
    dev_save_destroy(save); // Windows lets nobody read the file before
    const std::vector<uint8_t> whole = read(path);
    CHECK(whole.size() == 65536 && whole[0x1000] == 1 && whole[0x2000] == 2 && whole[0x3000] == 3 && whole[0x4000] == 4);

    std::filesystem::remove(path);
    std::filesystem::remove(other);
    std::puts("dev_save_disk_test ok");
}
