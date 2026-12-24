// The Quick Save's file (runtime/dev_replace_file.h): the new one takes the place of the old one, and when that cannot be
// done the old one is still there.
#include "dev_replace_file.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "replace file check failed, line %d\n", __LINE__); std::exit(1); } } while (0)

static void write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

static std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int main() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "ivalice-replace-file-test";
    std::filesystem::remove_all(folder);
    CHECK(std::filesystem::create_directory(folder));
    const std::filesystem::path state = folder / "state", finished = folder / "state.partial";
    const std::string state_name = state.string(), finished_name = finished.string();
    const auto files = [&] { return std::distance(std::filesystem::directory_iterator(folder), {}); };

    write(finished, "first");
    CHECK(dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == "first");
    write(finished, "second");
    CHECK(dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == "second" && files() == 1);

    // The new file cannot be moved (here: it is not there). The old Quick Save stays.
    CHECK(!dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == "second" && files() == 1);

    // Something of an earlier attempt is still there.
    write(folder / "state.old", "zero");
    write(finished, "third");
    CHECK(dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == "third");

    std::filesystem::remove_all(folder);
    std::puts("dev_replace_file_test ok");
}
