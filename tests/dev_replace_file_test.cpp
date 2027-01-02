// The Quick Save's file (runtime/dev_replace_file.h): the new one takes the place of the old one, and when that cannot be
// done the old one is still there.
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "dev_replace_file.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#if defined(__linux__)
#include <cerrno>
#include <cstdio>
#include <sys/resource.h>
#endif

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

    // The old Quick Save is read-only, as a copy from a backup can be. Before, its remains blocked every later one.
    std::filesystem::permissions(state, std::filesystem::perms::owner_read);
    for (const char* text : {"fourth", "fifth"}) {
        write(finished, text);
        CHECK(dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == text && files() == 1);
    }

    // The PC went off in the middle: only the old Quick Save is there. It must not stay hidden.
    std::filesystem::rename(state, folder / "state.old");
    dev_bring_back_old_file(state_name.c_str());
    CHECK(read(state) == "fifth" && files() == 1);

    // With a Quick Save in place, nothing takes its place.
    write(folder / "state.old", "zero");
    dev_bring_back_old_file(state_name.c_str());
    CHECK(read(state) == "fifth" && files() == 2);

#ifdef _WIN32
    // Try an exclusive lock, a reader that blocks renames and a lock that blocks only reading.
    write(finished, "sixth");
    const DWORD sharing_modes[] = {0, FILE_SHARE_READ, FILE_SHARE_DELETE | FILE_SHARE_WRITE};
    for (DWORD sharing : sharing_modes) {
        HANDLE held = CreateFileW(state.c_str(), GENERIC_READ, sharing, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        dev_bring_back_old_file(state_name.c_str());
        const bool saved = dev_replace_file(finished_name.c_str(), state_name.c_str()) != 0;
        CHECK(CloseHandle(held));
        CHECK(!saved && read(state) == "fifth" && read(folder / "state.old") == "zero");
        CHECK(read(finished) == "sixth" && files() == 3);
    }
    CHECK(std::filesystem::remove(finished));
#endif

#if defined(__linux__)
    // Even when this process cannot open another file, rename can still overwrite an existing state.
    struct rlimit original {};
    CHECK(getrlimit(RLIMIT_NOFILE, &original) == 0);
    auto limited = original;
    limited.rlim_cur = 0;
    CHECK(setrlimit(RLIMIT_NOFILE, &limited) == 0);
    errno = 0;
    auto* probe = std::fopen(state_name.c_str(), "rb");
    const bool blocked = !probe && errno == EMFILE;
    if (probe) std::fclose(probe);
    dev_bring_back_old_file(state_name.c_str());
    CHECK(setrlimit(RLIMIT_NOFILE, &original) == 0);
    CHECK(blocked);
    CHECK(read(state) == "fifth" && read(folder / "state.old") == "zero" && files() == 2);
#endif

#ifndef _WIN32
    // A failed POSIX save with both names occupied must leave both files in place.
    CHECK(!dev_replace_file(finished_name.c_str(), state_name.c_str()));
    CHECK(read(state) == "fifth" && read(folder / "state.old") == "zero" && files() == 2);
#endif

    // Only the old Quick Save is there, and the new file cannot be moved. Before, the old one was deleted then.
    std::filesystem::remove(state);
#ifdef _WIN32
    // If the only backup is busy, don't clear its read-only attribute or discard it.
    const auto pending = folder / "state.old";
    std::filesystem::permissions(pending, std::filesystem::perms::owner_read);
    HANDLE held = CreateFileW(pending.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    const bool saved = dev_replace_file(finished_name.c_str(), state_name.c_str()) != 0;
    CHECK(CloseHandle(held));
    CHECK(!saved && !std::filesystem::exists(state) && read(pending) == "zero");
    CHECK(GetFileAttributesW(pending.c_str()) & FILE_ATTRIBUTE_READONLY);
    std::filesystem::permissions(pending, std::filesystem::perms::owner_all);
#endif
    CHECK(!dev_replace_file(finished_name.c_str(), state_name.c_str()) && read(state) == "zero" && files() == 1);

#ifndef _WIN32
    const auto backup = folder / "state.old";
    const auto unrelated = folder / "unrelated";
    std::filesystem::rename(state, unrelated);
    std::filesystem::create_symlink(unrelated, backup);
    dev_bring_back_old_file(state_name.c_str());
    CHECK(std::filesystem::is_symlink(backup) && !std::filesystem::exists(state) && read(unrelated) == "zero");
    CHECK(std::filesystem::remove(backup));
    CHECK(std::filesystem::create_directory(backup));
    dev_bring_back_old_file(state_name.c_str());
    CHECK(std::filesystem::is_directory(backup) && !std::filesystem::exists(state));
    CHECK(std::filesystem::remove(backup));

    // A dangling destination is still occupied. The backup can be read-only.
    write(backup, "backup");
    std::filesystem::permissions(backup, std::filesystem::perms::owner_read);
    std::filesystem::create_symlink(folder / "missing", state);
    dev_bring_back_old_file(state_name.c_str());
    CHECK(std::filesystem::is_symlink(state) && read(backup) == "backup");
    CHECK(!std::filesystem::exists(folder / "missing") && std::filesystem::remove(state));
    dev_bring_back_old_file(state_name.c_str());
    CHECK(read(state) == "backup" && !std::filesystem::exists(backup) && read(unrelated) == "zero");
#endif

    std::filesystem::remove_all(folder);
    std::puts("dev_replace_file_test ok");
}
