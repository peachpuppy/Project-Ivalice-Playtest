/* Windows console test for startup and save advice. Intercept the launcher's Windows calls so
 * no files, child processes or dialogs are opened. Build from the scratch root with
 * clang -municode -Itools/launcher tests/launcher_messages_test.c -o launcher_messages_test.exe
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static DWORD simulated_exit;
static int missing_python;
static int failed_start;
static int log_available;
static int dialog_count;
static wchar_t dialog[4096];
static wchar_t forwarded[4096];

static int capture_command(const wchar_t *command) {
    wcscpy(forwarded, command);
    return !failed_start;
}

static void require_message(int ok, const char *description) {
    if (!ok) {
        fprintf(stderr, "FAIL %s (exit %lu, log %d)\n", description, (unsigned long)simulated_exit, log_available);
        exit(EXIT_FAILURE);
    }
}

static void capture_dialog(const wchar_t *message) {
    require_message(wcslen(message) < sizeof dialog / sizeof dialog[0], "dialog length");
    wcscpy(dialog, message);
    ++dialog_count;
}

static HANDLE pretend_open(DWORD mode) {
    /* Never provide VERSION.txt. Only the log can be opened. */
    if (mode == OPEN_ALWAYS && log_available) {
        return (HANDLE)(uintptr_t)1;
    }
    return INVALID_HANDLE_VALUE;
}

static int describe_log(BY_HANDLE_FILE_INFORMATION *info) {
    ZeroMemory(info, sizeof *info);
    info->nNumberOfLinks = 1;
    return TRUE;
}

#define MessageBoxW(owner, message, title, flags) capture_dialog(message)
#define GetModuleFileNameW(module, path, size) swprintf(path, size, L"C:\\Synthetic folder\\Test.exe")
#define CreateFileW(path, access, share, security, mode, flags, template_file) pretend_open(mode)
#define ReadFile(...) FALSE
#define CloseHandle(...) ((void)0)
#define GetFileAttributesW(...) (missing_python ? INVALID_FILE_ATTRIBUTES : FILE_ATTRIBUTE_NORMAL)
#define GetFileType(...) FILE_TYPE_DISK
#define GetFileInformationByHandle(file, info) describe_log(info)
#define SetEndOfFile(...) TRUE
#define GetStdHandle(...) NULL
#define CreateProcessW(app, command, ...) capture_command(command)
#define WaitForSingleObject(...) ((void)0)
#define GetExitCodeProcess(process, code) ((void)(*(code) = simulated_exit))
#define GetEnvironmentVariableW(name, path, size) swprintf(path, size, L"C:\\Example data")
#include "ivalice_launcher.c"

static void simulate_launch(DWORD code, int with_log) {
    simulated_exit = code;
    log_available = with_log;
    dialog[0] = L'\0';
    dialog_count = 0;
    int status = wWinMain(NULL, NULL, NULL, 0);
    require_message(status == (int)code, "exit status");
    require_message(dialog_count == (code != 0), "one dialog on error only");
    if (code == 6) {
        require_message(!wcsstr(dialog, L"Copies of earlier saves are in"), "no promise of backups");
        require_message(wcsstr(dialog, L"If no backup exists, keep the damaged file") != NULL, "first import");
        require_message(wcsstr(dialog, L"rename the damaged current.bin") != NULL, "keep rename instructions");
        require_message(!wcsstr(dialog, L"newest backup"), "newest file may be damaged");
        require_message(wcsstr(dialog, L"If available, check the log") != NULL, "optional recovery hint");
    }
    require_message(!wcsstr(dialog, L"include that file"), "no request for full log");
    require_message(!wcsstr(dialog, L"run Setup again"), "no in-place reinstall");
}

static void check_reinstall(void) {
    simulate_launch(1, TRUE);
    require_message(wcsstr(dialog, L"Keep this folder") != NULL, "preserve existing installation");
    require_message(wcsstr(dialog, L"new folder") != NULL, "extract elsewhere");
    require_message(wcsstr(dialog, L"Setup.cmd there") != NULL, "set up fresh extraction");
    require_message(!wcsstr(dialog, L"last-session"), "no session details before game starts");
}

static void check_session(DWORD code, const wchar_t *advice) {
    simulate_launch(code, TRUE);
    require_message(wcsstr(dialog, advice) != NULL, "exit-specific advice with log");
    require_message(wcsstr(dialog, L"C:\\Synthetic folder\\last-session.txt") != NULL, "actual log path");
    require_message(wcsstr(dialog, L"Keep the log private") != NULL, "privacy advice");
    require_message(wcsstr(dialog, L"personal paths removed") != NULL, "redaction advice");
    require_message(!wcsstr(dialog, L"No session log"), "no missing log warning on success");

    simulate_launch(code, FALSE);
    require_message(wcsstr(dialog, advice) != NULL, "exit-specific advice without log");
    require_message(wcsstr(dialog, L"No session log was written.") != NULL, "no log available");
    require_message(!wcsstr(dialog, L"last-session") && !wcsstr(dialog, L"Details are in") &&
                    !wcsstr(dialog, L"written in") && !wcsstr(dialog, L"excerpt"), "no phantom file");
}

static void check_profile(DWORD code, wchar_t *arguments, int with_log, const wchar_t *advice) {
    simulated_exit = code;
    log_available = with_log;
    dialog_count = 0;
    forwarded[0] = L'\0';
    int result = wWinMain(NULL, NULL, arguments, 0);
    require_message(result == (int)code && dialog_count == 1, "profile error");
    require_message(wcsstr(forwarded, L" --version " IVALICE_LAUNCH_VERSION L" ") != NULL, "layout forwarded");
    size_t length = wcslen(forwarded);
    require_message(length >= wcslen(arguments) &&
                    wcscmp(forwarded + length - wcslen(arguments), arguments) == 0, "arguments preserved");
    require_message(wcsstr(dialog, advice) != NULL && wcsstr(dialog, L"--saves") != NULL, "profile guidance");
    require_message(!wcsstr(dialog, L"Example data") && !wcsstr(dialog, L"LOCALAPPDATA") &&
                    !wcsstr(dialog, L"rename"), "do not change the default profile");
    require_message(wcsstr(dialog, with_log ? L"Keep the log private" : L"No session log was written.") != NULL,
                    "profile log advice");
}

static void check_controls_option(DWORD code) {
    wchar_t arguments[] = L"--controls \"Profiles\\\x03A9 layout.ini\"";
    simulated_exit = code;
    log_available = FALSE;
    dialog_count = 0;
    forwarded[0] = L'\0';
    int status = wWinMain(NULL, NULL, arguments, 0);
    require_message(status == (int)code && dialog_count == 1, "controls option status");
    require_message(wcsstr(forwarded, arguments) != NULL, "preserve Unicode controls path");
    require_message((wcsstr(dialog, L"Setup.cmd there") != NULL) == (code == 9), "fresh folder only for setup");
    require_message(!wcsstr(dialog, L"--saves") && !wcsstr(dialog, L"Example data") &&
                    !wcsstr(dialog, L"layout.ini"), "no profile assumptions or options in message");
}

static void check_oversized_command(void) {
    wchar_t arguments[2048] = L"--saves=";
    for (size_t i = wcslen(arguments); i + 1 < sizeof arguments / sizeof arguments[0]; ++i) {
        arguments[i] = L'x';
    }
    forwarded[0] = L'\0';
    dialog_count = 0;
    int status = wWinMain(NULL, NULL, arguments, 0);
    require_message(status == 1 && !forwarded[0] && dialog_count == 1 && wcsstr(dialog, L"too long"),
                    "never forward a truncated profile");
}

int wmain(void) {
    missing_python = TRUE;
    check_reinstall();
    missing_python = FALSE;
    failed_start = TRUE;
    check_reinstall();
    failed_start = FALSE;
    simulate_launch(0, TRUE);
    simulate_launch(0, FALSE);
    check_session(3, L"\\saves\\review");
    check_session(4, L"reopen this installation");
    check_session(5, L"progress you saved was kept");
    check_session(6, L"\\saves\\backups");
    check_session(7, L"not allowed to use the game folder");
    require_message(wcsstr(dialog, L"Keep the old folder") != NULL, "progress can wait in the locked folder");
    check_session(8, L"\\build\\DevBoot");
    require_message(wcsstr(dialog, L"your own Windows account is an administrator") != NULL, "whose saves are opened");
    check_session(1, L"code 1");
    require_message(!wcsstr(dialog, L"Setup.cmd"), "generic errors keep generic advice");
    check_session(9, L"writable folder and run Setup.cmd there");
    require_message(wcsstr(dialog, L"wait for it to finish") && wcsstr(dialog, L"keep this folder") &&
                    wcsstr(dialog, L"Do not run it as administrator"), "preserve the incomplete installation");
    check_controls_option(1);
    check_controls_option(9);
    check_session(42, L"code 42");
    check_profile(3, L"--saves \"Profiles\\Two Words\"", FALSE, L"review folder");
    check_profile(4, L"--saves=Profiles\\Other", TRUE, L"same options");
    check_profile(6, L"--s=\"Another Profile\"", FALSE, L"backups folder");
    check_profile(6, L"--sav Profile", TRUE, L"keep the damaged file");
    check_oversized_command();
    puts("PASS Windows launcher messages (29 synthetic cases)");
    return EXIT_SUCCESS;
}
