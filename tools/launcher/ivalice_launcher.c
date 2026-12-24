/* Project Ivalice playtest launcher (Windows).
 *
 * Built on the player's PC by the playtest Setup with the bundled compiler, twice:
 *   (no option)          -> "Project Ivalice (Widescreen).exe"
 *   -DIVALICE_STANDARD   -> "Project Ivalice (Standard).exe"
 * (Plain on/off switches: Windows PowerShell 5.1 drops quotes inside arguments.)
 * It sits in the playtest folder and runs, without a console window:
 *   tools\python\python.exe -B game\tools\play.py --build build --version <version>
 * play.py's messages go to last-session.txt next to this program (last-session-2.txt and so
 * on while another copy of the game is using the first one). If the session ends with an
 * error, a message box points there. The exit codes 3 to 6 of play.py get their own messages.
 * Saves are handled by play.py as before.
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
    /* Another copy of the game is open and holds that log: use the next free one, so that this
     * session's messages are kept and the message box points to the right file. */
    for (int n = 2; n <= 9 && output == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION; ++n) {
        swprintf(log, MAX_PATH + 64, L"%ls\\last-session-%d.txt", root, n);
        output = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    }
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
    /* The same folder that play.py uses unless --saves is given; the log always has the exact one. */
    wchar_t data[MAX_PATH] = L"";
    DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", data, MAX_PATH);
    if (got == 0 || got >= MAX_PATH) wcscpy(data, L"%LOCALAPPDATA%");
    wchar_t text[4 * MAX_PATH + 1024];
    const size_t room = sizeof text / sizeof text[0];
    if (code == 3) { /* play.py REVIEW_EXIT */
        swprintf(text, room,
                 L"The progress you saved in this session was kept, but not as your main save.\n\n"
                 L"The main save changed while you were playing. This happens when the game is open twice. "
                 L"The newer main save was not replaced.\n\n"
                 L"This session's save is in the \"review\" folder:\n%ls\\ProjectIvalice\\saves\\review\n\n"
                 L"To play on from it, close the game, rename current.bin in the \"saves\" folder, copy the review "
                 L"file there and name the copy current.bin.\n\nDetails are in:\n%ls", data, log);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 4) { /* play.py BLOCKED_EXIT */
        swprintf(text, room,
                 L"Project Ivalice could not write to your save folder:\n%ls\\ProjectIvalice\\saves\n\n"
                 L"Your main save was not changed. Any progress you saved in the last session is still kept with "
                 L"the game and will be picked up when you start the game again.\n\n"
                 L"First check that the disk is not full and that you are allowed to change files in that "
                 L"folder.\n\nThe reason is written in:\n%ls", data, log);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 5) { /* play.py KEPT_EXIT */
        swprintf(text, room,
                 L"The game ended with an error, but the progress you saved was kept.\n\n"
                 L"Details are in:\n%ls\n\nPlease include that file when you report the problem.", log);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 6) { /* play.py DAMAGED_EXIT */
        swprintf(text, room,
                 L"Your save file is damaged or is not a game save, so the game was not started. The file was not "
                 L"changed.\n\nCopies of earlier saves are in:\n%ls\\ProjectIvalice\\saves\\backups\n\n"
                 L"To use one, rename the damaged current.bin in the \"saves\" folder, copy the newest backup there "
                 L"and name the copy current.bin.\n\nDetails are in:\n%ls", data, log);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code != 0) {
        swprintf(text, room,
                 L"The game session ended with an error (code %lu). Your save was not changed.\n\n"
                 L"Details are in:\n%ls\n\nPlease include that file when you report the problem.",
                 (unsigned long)code, log);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONERROR);
    }
    return (int)code;
}
