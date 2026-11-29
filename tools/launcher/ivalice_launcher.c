/* Project Ivalice playtest launcher (Windows).
 *
 * Built on the player's PC by the playtest Setup with the bundled compiler, twice:
 *   (no option)          -> "Project Ivalice (Widescreen).exe"
 *   -DIVALICE_STANDARD   -> "Project Ivalice (Standard).exe"
 * (Plain on/off switches: Windows PowerShell 5.1 drops quotes inside arguments.)
 * It sits in the playtest folder and runs, without a console window:
 *   tools\python\python.exe -B game\tools\play.py --build build --version <version>
 * play.py's messages go to last-session.txt next to this program. If the session ends
 * with an error, a message box points there. Saves are handled by play.py as before.
 * Message boxes are titled with the first line of VERSION.txt, if present.
 *
 * Copyright (C) 2026 Project Ivalice contributors. SPDX-License-Identifier: GPL-3.0-or-later
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#ifdef IVALICE_STANDARD
#define IVALICE_LAUNCH_VERSION L"standard"
#else
#define IVALICE_LAUNCH_VERSION L"widescreen"
#endif

static wchar_t release_title[128] = L"Project Ivalice";

/* First line of VERSION.txt (plain ASCII, e.g. "Project Ivalice v0.2.0"), if present. */
static void read_release(const wchar_t* root) {
    wchar_t path[MAX_PATH + 32];
    swprintf(path, MAX_PATH + 32, L"%ls\\VERSION.txt", root);
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    char text[100] = {0};
    DWORD got = 0;
    if (ReadFile(file, text, sizeof text - 1, &got, NULL)) {
        DWORD n = 0;
        while (n < got && text[n] >= 32 && text[n] < 127) { release_title[n] = (wchar_t)text[n]; ++n; }
        if (n) release_title[n] = L'\0';
    }
    CloseHandle(file);
}

static void fail(const wchar_t* text) {
    MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONERROR);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show) {
    (void)instance; (void)previous; (void)show;
    wchar_t root[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, root, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) { fail(L"Could not find the playtest folder."); return 1; }
    wchar_t* slash = wcsrchr(root, L'\\');
    if (!slash) { fail(L"Could not find the playtest folder."); return 1; }
    *slash = L'\0';
    read_release(root);

    wchar_t python[MAX_PATH + 64], log[MAX_PATH + 64], command[4 * MAX_PATH + 256];
    swprintf(python, MAX_PATH + 64, L"%ls\\tools\\python\\python.exe", root);
    swprintf(log, MAX_PATH + 64, L"%ls\\last-session.txt", root);
    if (GetFileAttributesW(python) == INVALID_FILE_ATTRIBUTES) {
        fail(L"tools\\python\\python.exe is missing. Please unzip the whole playtest package again.");
        return 1;
    }
    swprintf(command, 4 * MAX_PATH + 256,
             L"\"%ls\" -B -u \"%ls\\game\\tools\\play.py\" --build \"%ls\\build\" --version " IVALICE_LAUNCH_VERSION L" %ls",
             python, root, root, args ? args : L"");

    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE output = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    STARTUPINFOW start = {0};
    start.cb = sizeof start;
    if (output != INVALID_HANDLE_VALUE) {
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        start.hStdOutput = output;
        start.hStdError = output;
    }
    PROCESS_INFORMATION process = {0};
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, root, &start, &process)) {
        if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
        fail(L"Could not start the game. Please run Setup again.");
        return 1;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    if (code != 0) {
        wchar_t text[MAX_PATH + 256];
        swprintf(text, MAX_PATH + 256,
                 L"The game session ended with an error (code %lu). Your save was not changed.\n\n"
                 L"Details are in:\n%ls\n\nPlease include the error message when you report the problem.",
                 (unsigned long)code, log);
        fail(text);
    }
    return (int)code;
}
