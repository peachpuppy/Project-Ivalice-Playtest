/* Windows-only console regression for the launcher's session log. No launcher or game is started.
 * Build with clang -municode -Igame/tools/launcher launcher_log_test.c -o log_test.exe -luser32
 * Uses a new temporary directory and retains the fixtures. Exit 77 means symlink creation was unavailable.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "ivalice_launcher.c"
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

static SECURITY_ATTRIBUTES inherited_log = {sizeof(SECURITY_ATTRIBUTES), NULL, TRUE};
static const char sample[] = "synthetic progress";
static const LONGLONG protected_bytes = 128LL * 1024 * 1024;  /* First size the launcher must refuse. */

static void check_result(int passed, const char *operation) {
    if (!passed) {
        DWORD error = GetLastError();
        fprintf(stderr, "FAIL %s (last Windows error %lu)\n", operation, (unsigned long)error);
        exit(EXIT_FAILURE);
    }
}

static void enter_scratch_directory(void) {
    wchar_t temporary[MAX_PATH], folder[MAX_PATH];
    DWORD count = GetTempPathW(MAX_PATH, temporary);
    check_result(count > 0 && count < MAX_PATH, "temporary path");
    int length = swprintf(folder, MAX_PATH, L"%lslauncher QA [%lu-%llu]", temporary,
                          (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    check_result(length > 0 && length < MAX_PATH, "scratch path length");
    check_result(CreateDirectoryW(folder, NULL), "create a new scratch directory");
    check_result(SetCurrentDirectoryW(folder), "enter scratch directory");
    wprintf(L"Fixtures retained in %ls\n", folder);
}

static void write_sample(HANDLE file) {
    DWORD written = 0;
    check_result(WriteFile(file, sample, sizeof sample, &written, NULL) && written == sizeof sample, "write sample");
}

static void create_sample(const wchar_t *path, LONGLONG size) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    check_result(file != INVALID_HANDLE_VALUE, "create synthetic input");
    if (size > (LONGLONG)sizeof sample) {
        /* Avoid allocating a cartridge-sized file just to check the boundary. */
        DWORD returned = 0;
        LARGE_INTEGER end;
        end.QuadPart = size;
        check_result(DeviceIoControl(file, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &returned, NULL), "sparse file");
        check_result(SetFilePointerEx(file, end, NULL, FILE_BEGIN) && SetEndOfFile(file), "extend sparse file");
        end.QuadPart = 0;
        check_result(SetFilePointerEx(file, end, NULL, FILE_BEGIN), "rewind sparse file");
    }
    write_sample(file);
    check_result(CloseHandle(file), "close synthetic input");
}

static void check_preserved(const wchar_t *path, LONGLONG expected_bytes) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    check_result(file != INVALID_HANDLE_VALUE, "read preserved input");
    LARGE_INTEGER size;
    check_result(GetFileSizeEx(file, &size) && size.QuadPart == expected_bytes, "preserved input size");
    DWORD count = 0;
    char bytes[sizeof sample];
    check_result(ReadFile(file, bytes, sizeof bytes, &count, NULL) && count == sizeof bytes, "read input bytes");
    check_result(memcmp(bytes, sample, sizeof bytes) == 0, "preserved input contents");
    check_result(CloseHandle(file), "close preserved input");
}

static void check_normal_log(void) {
    const wchar_t *name = L"last-session.txt";
    HANDLE file = open_session_log(name, &inherited_log);
    check_result(file != INVALID_HANDLE_VALUE, "create new log");
    DWORD flags = 0;
    check_result(GetHandleInformation(file, &flags) && (flags & HANDLE_FLAG_INHERIT), "inheritable log");
    write_sample(file);
    HANDLE second = open_session_log(name, &inherited_log);
    DWORD error = GetLastError();
    check_result(second == INVALID_HANDLE_VALUE && error == ERROR_SHARING_VIOLATION, "concurrent writer fallback");
    check_result(CloseHandle(file), "close new log");
    check_preserved(name, sizeof sample);
    file = open_session_log(name, &inherited_log);
    check_result(file != INVALID_HANDLE_VALUE, "reuse old log");
    check_result(CloseHandle(file), "close reused log");
    WIN32_FILE_ATTRIBUTE_DATA details;
    check_result(GetFileAttributesExW(name, GetFileExInfoStandard, &details), "read reused log size");
    check_result(details.nFileSizeHigh == 0 && details.nFileSizeLow == 0, "truncate old log");
}

static void check_protected_size(const wchar_t *name, LONGLONG size) {
    create_sample(name, size);
    check_result(open_session_log(name, &inherited_log) == INVALID_HANDLE_VALUE, "refuse large input");
    check_preserved(name, size);
}

static void check_hard_link(void) {
    const wchar_t *target = L"sample input.nds";
    const wchar_t *alias = L"last-session-2.txt";
    create_sample(target, sizeof sample);
    check_result(CreateHardLinkW(alias, target, NULL), "create a second name for sample input");
    check_result(open_session_log(alias, &inherited_log) == INVALID_HANDLE_VALUE, "refuse hard link");
    check_preserved(target, sizeof sample);
    check_preserved(alias, sizeof sample);
}

static int check_symbolic_link(void) {
    /* A separate single-link target prevents the hard-link guard from masking a reparse bug. */
    const wchar_t *target = L"another input.nds";
    const wchar_t *alias = L"last-session-3.txt";
    create_sample(target, sizeof sample);
    if (!CreateSymbolicLinkW(alias, target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        DWORD error = GetLastError();
        if (error == ERROR_PRIVILEGE_NOT_HELD) {
            fprintf(stderr, "SKIP reparse check only (Windows error %lu)\n", (unsigned long)error);
            return 77;
        }
        check_result(0, "create symbolic link");
    }
    check_result(open_session_log(alias, &inherited_log) == INVALID_HANDLE_VALUE, "refuse reparse point");
    check_preserved(target, sizeof sample);
    DWORD attributes = GetFileAttributesW(alias);
    check_result(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT), "keep link");
    wprintf(L"PASS session log symbolic link protection\n");
    return EXIT_SUCCESS;
}

int wmain(int argc, wchar_t **argv) {
    const int standard = argc == 1 || (argc == 2 && wcscmp(argv[1], L"--standard") == 0);
    const int symlink = argc == 1 || (argc == 2 && wcscmp(argv[1], L"--symlink") == 0);
    if (!standard && !symlink) {
        fprintf(stderr, "Usage: launcher_log_test [--standard|--symlink]\n");
        return EXIT_FAILURE;
    }
    enter_scratch_directory();
    if (standard) {
        check_normal_log();
        check_protected_size(L"exact boundary.txt", protected_bytes);
        check_protected_size(L"above boundary.txt", protected_bytes + 1);
        check_hard_link();
        wprintf(L"PASS ordinary logs, size limits and hard links\n");
    }
    return symlink ? check_symbolic_link() : EXIT_SUCCESS;
}
