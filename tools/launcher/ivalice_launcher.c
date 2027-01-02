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
 * error, a message box points there. The exit codes 3 to 9 of play.py get their own messages.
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

/* Opening with CREATE_ALWAYS would truncate a game copy linked to the log
 * before we could inspect it. Check the open handle, then clear that file only. */
static HANDLE open_session_log(const wchar_t *path, SECURITY_ATTRIBUTES *inherit) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, inherit, OPEN_ALWAYS,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE) return file;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(file) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        info.nNumberOfLinks != 1 || info.nFileSizeHigh || info.nFileSizeLow >= 128u * 1024 * 1024 ||
        !SetEndOfFile(file)) {
        CloseHandle(file);
        return INVALID_HANDLE_VALUE;
    }
    return file;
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
        fail(L"tools\\python\\python.exe is missing or inaccessible.\n\n"
             L"Keep this folder for save recovery. Extract the full ZIP into a new folder and run Setup.cmd there.");
        return 1;
    }
    const size_t command_room = sizeof command / sizeof command[0];
    const wchar_t *options = args ? args : L"";
    int prefix_length = swprintf(command, command_room,
             L"\"%ls\" -B -u \"%ls\\game\\tools\\play.py\" --build \"%ls\\build\" --version " IVALICE_LAUNCH_VERSION L" ",
             python, root, root);
    if (prefix_length < 0 || (size_t)prefix_length + wcslen(options) >= command_room) {
        fail(L"The launch command is too long. Shorten the paths and try again with the same save folder.");
        return 1;
    }

    wcscpy(command + prefix_length, options);

    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE output = open_session_log(log, &inherit);
    /* Skip a busy or unsafe log and use a separate name for this session. */
    for (int n = 2; n <= 9 && output == INVALID_HANDLE_VALUE; ++n) {
        swprintf(log, MAX_PATH + 64, L"%ls\\last-session-%d.txt", root, n);
        output = open_session_log(log, &inherit);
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
        fail(L"Could not start the game. Keep this folder for save recovery.\n\n"
             L"If you need to reinstall, extract the full ZIP into a new folder and run Setup.cmd there.");
        return 1;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    wchar_t details[MAX_PATH + 256] = L"No session log was written.";
    if (output != INVALID_HANDLE_VALUE) {
        swprintf(details, sizeof details / sizeof details[0],
                 L"Session log\n%ls\n\nKeep the log private. If asked, share only a short excerpt "
                 L"with names and personal paths removed.", log);
    }
    /* Python accepts abbreviated options and quoted paths. Avoid guessing the selected
     * profile or telling players to rename files under the default profile. */
    const int has_arguments = options[wcsspn(options, L" \t")] != L'\0';
    wchar_t text[4 * MAX_PATH + 1024];
    const size_t room = sizeof text / sizeof text[0];
    if (has_arguments && (code == 3 || code == 4 || code == 6)) {
        const wchar_t *advice;
        if (code == 3) {
            advice = L"Your main save changed. This session's progress is in the review folder.";
        } else if (code == 4) {
            advice = L"Could not access the save files. Check free space and permissions. Keep this installation "
                     L"and reopen it with the same options to check for recoverable saves.";
        } else {
            advice = L"The game did not start. The damaged current.bin was left unchanged. "
                     L"Check for a copy in the backups folder. If no backup exists, keep the damaged file.";
        }
        swprintf(text, room, L"%ls\n\nUse the save folder for this launch. If you supplied --saves, "
                 L"use that folder. Check the location before changing any files.\n\n%ls", advice, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
        return (int)code;
    }
    wchar_t data[MAX_PATH] = L"";
    DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", data, MAX_PATH);
    if (got == 0 || got >= MAX_PATH) wcscpy(data, L"%LOCALAPPDATA%");
    if (code == 3) { /* play.py REVIEW_EXIT */
        swprintf(text, room,
                 L"The progress you saved in this session was kept, but not as your main save.\n\n"
                 L"The main save changed while you were playing. This happens when the game is open twice. "
                 L"The newer main save was not replaced.\n\n"
                 L"This session's save is in the \"review\" folder:\n%ls\\ProjectIvalice\\saves\\review\n\n"
                 L"To play on from it, close the game, rename current.bin in the \"saves\" folder, copy the review "
                 L"file there and name the copy current.bin.\n\n%ls", data, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 4) { /* play.py BLOCKED_EXIT */
        swprintf(text, room,
                 L"Project Ivalice could not write to your save folder:\n%ls\\ProjectIvalice\\saves\n\n"
                 L"Keep the game folder. After fixing the problem, reopen this installation "
                 L"to check for recoverable saves.\n\n"
                 L"First check that neither the disk of that folder nor the disk of the game folder is full, and that "
                 L"you are allowed to change files in that folder.\n\n%ls", data, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 5) { /* play.py KEPT_EXIT */
        swprintf(text, room,
                 L"The game ended with an error, but the progress you saved was kept.\n\n"
                 L"%ls", details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 6) { /* play.py DAMAGED_EXIT */
        swprintf(text, room,
                 L"Your save file is damaged or is not a game save, so the game was not started. The file was not "
                 L"changed.\n\nCheck for a backup here:\n%ls\\ProjectIvalice\\saves\\backups\n\n"
                 L"If available, check the log for a suggested .bin file.\n"
                 L"If you have a good backup, rename the damaged current.bin in the \"saves\" folder, "
                 L"copy that backup there and name the copy current.bin.\n"
                 L"If no backup exists, keep the damaged file. Check any original export.\n\n%ls", data, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 7) { /* play.py LOCKED_EXIT */
        swprintf(text, room,
                 L"This account is not allowed to use the game folder, so the game was not started. "
                 L"Your saves were not changed.\n\n"
                 L"Extract the full ZIP into a new folder that you can write to, for example on the desktop, "
                 L"and run Setup.cmd there. Do not run it as administrator.\n\n"
                 L"Keep the old folder: it may hold progress from a session that did not close normally.\n\n%ls",
                 details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 8) { /* play.py UNREAD_EXIT */
        swprintf(text, room,
                 L"The game could not open a file that an earlier session left in the game folder, so the game was "
                 L"not started. The file may hold progress that is not in your main save yet.\n\n"
                 L"The file is in this folder. The session log gives its name:\n%ls\\build\\DevBoot\n\n"
                 L"Keep this folder and start the game again. If this message comes back and your own Windows "
                 L"account is an administrator, right-click the game and choose \"Run as administrator\" once. After "
                 L"that, start it normally. Do not use another account's password for this: the game would open that "
                 L"account's saves, not yours.\n\n"
                 L"To play on without that progress, extract the full ZIP into a new folder and run Setup.cmd there."
                 L"\n\n%ls", root, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONWARNING);
    } else if (code == 9) { /* play.py SETUP_EXIT */
        swprintf(text, room,
                 L"The game program is missing. If Setup is open, wait for it to finish.\n\n"
                 L"If Setup stopped, keep this folder for save recovery. Extract the full ZIP into a new "
                 L"writable folder and run Setup.cmd there. Do not run it as administrator.\n\n%ls", details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONERROR);
    } else if (code == 10) { /* play.py TRADE_EXIT */
        MessageBoxW(NULL,
                    L"Trade does not work in this version yet, so the game had to stop.\n\n"
                    L"It needs the wireless connection to a second DS. The progress you saved is kept. "
                    L"Start the game again to play on.",
                    release_title, MB_OK | MB_ICONINFORMATION);
    } else if (code != 0) {
        swprintf(text, room,
                 L"The game session ended with an error (code %lu). Check your progress before restoring a backup.\n\n"
                 L"Keep this folder for save recovery. Reopen this installation after fixing the problem.\n\n%ls",
                 (unsigned long)code, details);
        MessageBoxW(NULL, text, release_title, MB_OK | MB_ICONERROR);
    }
    return (int)code;
}
