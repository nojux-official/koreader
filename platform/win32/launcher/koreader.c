/* koreader.exe -- windowless GUI launcher stub for the KOReader win32 port.
 *
 * KOReader's real entry point is the console-subsystem `luajit.exe reader.lua`,
 * which pops a console window when double-clicked from Explorer. This stub is a
 * GUI-subsystem executable that reproduces what platform/common/koreader.sh
 * does:
 *
 *   1. resolve its own directory and make it the current directory, because
 *      ffi/loadlib.lua (libs/? + SetDllDirectoryA("libs"), common/?.dll) and
 *      setupkoenv.lua (relative package.path/cpath) are CWD-relative;
 *   2. canonicalize file arguments against the *caller's* CWD before that cd,
 *      so `koreader.exe ..\books\foo.epub` keeps working from anywhere;
 *   3. prepend the install directory and its `libs` to PATH;
 *   4. point KO_HOME at %APPDATA%\koreader for an installed (non-portable)
 *      tree, marked by the `installed.flag` file the installer writes;
 *   5. re-exec while the exit code is 85, KOReader's "restart in place" code,
 *      dropping the original arguments just like koreader.sh's `set --`.
 *
 * It deliberately does not link against lua51.dll: running reader.lua in
 * process would mean reimplementing setupkoenv.lua and ffi/loadlib.lua's
 * bootstrap in C, and it would change the process identity that KOReader's own
 * restart handling assumes.
 *
 * Console use (redirecting output, scripting) should go through koreader.cmd,
 * which is a console-subsystem launcher.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

/* Exit code frontend/ui/uimanager.lua's quit(85) asks the launcher to restart
 * the app with, mirroring platform/common/koreader.sh. */
#define KO_RESTART_EXIT_CODE 85

#define KO_MAX_CMDLINE 32768

static void wcat(WCHAR *buf, size_t cap, const WCHAR *text)
{
    size_t len = wcslen(buf);
    if (len + 1 >= cap)
        return;
    wcsncpy(buf + len, text, cap - len - 1);
    buf[cap - 1] = L'\0';
}

/* Append `arg` to `cmd`, quoted and escaped the way CommandLineToArgvW parses. */
static void wcat_quoted(WCHAR *cmd, size_t cap, const WCHAR *arg)
{
    wcat(cmd, cap, L"\"");
    for (const WCHAR *p = arg; *p; p++) {
        if (*p == L'"') {
            /* Escape as \" -- the backslash run before it is doubled below. */
            wcat(cmd, cap, L"\\\"");
            continue;
        }
        if (*p == L'\\') {
            /* Only special when it precedes a quote or terminates the arg. */
            size_t n = 0;
            const WCHAR *q = p;
            while (*q == L'\\') { n++; q++; }
            if (*q == L'"' || *q == L'\0')
                n *= 2;
            for (size_t i = 0; i < n; i++)
                wcat(cmd, cap, L"\\");
            p += n - 1;
            continue;
        }
        {
            WCHAR ch[2] = { *p, L'\0' };
            wcat(cmd, cap, ch);
        }
    }
    wcat(cmd, cap, L"\"");
}

/* Prepend "<dir>;<dir>\libs" to PATH in this process, so the child inherits it
 * through lpEnvironment == NULL. */
static void prepend_path(const WCHAR *dir)
{
    WCHAR path[KO_MAX_CMDLINE];
    WCHAR prefix[KO_MAX_CMDLINE / 2];
    path[0] = L'\0';
    if (!GetEnvironmentVariableW(L"PATH", path,
                                 sizeof(path) / sizeof(path[0]) - 2))
        path[0] = L'\0';

    prefix[0] = L'\0';
    wcat(prefix, sizeof(prefix) / sizeof(prefix[0]), dir);
    wcat(prefix, sizeof(prefix) / sizeof(prefix[0]), L";");
    wcat(prefix, sizeof(prefix) / sizeof(prefix[0]), dir);
    wcat(prefix, sizeof(prefix) / sizeof(prefix[0]), L"\\libs;");
    wcat(prefix, sizeof(prefix) / sizeof(prefix[0]), path);

    SetEnvironmentVariableW(L"PATH", prefix);
}

/* Mirror koreader.sh's KO_HOME handling: only an installed tree redirects the
 * writable data directory to %APPDATA%\koreader. An explicit KO_HOME always
 * wins, and a portable tree leaves it unset so datastorage.lua uses ".". */
static void set_ko_home_if_installed(const WCHAR *dir)
{
    WCHAR marker[MAX_PATH * 2];
    marker[0] = L'\0';
    wcat(marker, sizeof(marker) / sizeof(marker[0]), dir);
    wcat(marker, sizeof(marker) / sizeof(marker[0]), L"\\installed.flag");
    DWORD attr = GetFileAttributesW(marker);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
        return;

    WCHAR existing[8];
    if (GetEnvironmentVariableW(L"KO_HOME", existing,
                                sizeof(existing) / sizeof(existing[0])))
        return;

    WCHAR home[MAX_PATH * 2];
    home[0] = L'\0';
    if (!GetEnvironmentVariableW(L"APPDATA", home,
                                 sizeof(home) / sizeof(home[0]) - 16))
        return;
    wcat(home, sizeof(home) / sizeof(home[0]), L"\\koreader");
    SetEnvironmentVariableW(L"KO_HOME", home);
}

/* Build the full command line for `reader.lua`, canonicalizing file arguments
 * against the caller's working directory. */
static void build_cmdline(WCHAR *cmdline, size_t cap, const WCHAR *dir,
                          const WCHAR *caller_cwd, int argc, WCHAR **argv)
{
    WCHAR exe[MAX_PATH * 2];
    exe[0] = L'\0';
    wcat(exe, sizeof(exe) / sizeof(exe[0]), dir);
    wcat(exe, sizeof(exe) / sizeof(exe[0]), L"\\luajit.exe");

    cmdline[0] = L'\0';
    wcat_quoted(cmdline, cap, exe);
    wcat(cmdline, cap, L" ");
    wcat_quoted(cmdline, cap, L"reader.lua");

    for (int i = 1; i < argc; i++) {
        WCHAR arg[MAX_PATH * 4];
        wcsncpy(arg, argv[i], sizeof(arg) / sizeof(arg[0]) - 1);
        arg[sizeof(arg) / sizeof(arg[0]) - 1] = L'\0';

        /* Mirror koreader.sh: canonicalize a non-option argument that exists
         * relative to the original CWD, before the cd. */
        int rooted = (arg[0] == L'\\' || arg[0] == L'/');
        int drive = (arg[1] == L':');
        if (arg[0] != L'-' && arg[0] != L'\0' && !rooted && !drive) {
            WCHAR probe[MAX_PATH * 4];
            probe[0] = L'\0';
            wcat(probe, sizeof(probe) / sizeof(probe[0]), caller_cwd);
            wcat(probe, sizeof(probe) / sizeof(probe[0]), L"\\");
            wcat(probe, sizeof(probe) / sizeof(probe[0]), arg);
            if (GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES) {
                WCHAR full[MAX_PATH * 4];
                if (GetFullPathNameW(probe, sizeof(full) / sizeof(full[0]),
                                     full, NULL))
                    wcsncpy(arg, full, sizeof(arg) / sizeof(arg[0]) - 1);
            }
        }

        wcat(cmdline, cap, L" ");
        wcat_quoted(cmdline, cap, arg);
    }
}

/* Spawn luajit.exe, wait for it, and return its exit code ((DWORD) -1 on
 * failure, with GetLastError() preserved for the caller). */
static DWORD spawn(const WCHAR *dir, const WCHAR *cmdline)
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    WCHAR *mutable_cmd = _wcsdup(cmdline);
    if (!mutable_cmd)
        return (DWORD) -1;

    BOOL ok = CreateProcessW(NULL, mutable_cmd, NULL, NULL, FALSE,
                             CREATE_NO_WINDOW, NULL, dir, &si, &pi);
    DWORD last = GetLastError();
    free(mutable_cmd);
    if (!ok) {
        SetLastError(last);
        return (DWORD) -1;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = (DWORD) -1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

static void fatal(HINSTANCE instance, const WCHAR *detail)
{
    WCHAR msg[KO_MAX_CMDLINE];
    WCHAR buf[1024];
    msg[0] = L'\0';
    wcat(msg, sizeof(msg) / sizeof(msg[0]),
         L"KOReader failed to start.\n\n");
    wcat(msg, sizeof(msg) / sizeof(msg[0]), detail);
    buf[0] = L'\0';
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   NULL, GetLastError(), 0, buf,
                   sizeof(buf) / sizeof(buf[0]), NULL);
    wcat(msg, sizeof(msg) / sizeof(msg[0]), L"\n\n");
    wcat(msg, sizeof(msg) / sizeof(msg[0]), buf);
    MessageBoxW(NULL, msg, L"KOReader", MB_OK | MB_ICONERROR);
    (void) instance;
}

/* -municode makes the CRT entry point call wWinMain, which keeps the command
 * line Unicode all the way in. */
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev, LPWSTR cmdline_unused,
                    int show_unused)
{
    (void) prev; (void) cmdline_unused; (void) show_unused;

    WCHAR dir[MAX_PATH * 2];
    dir[0] = L'\0';
    if (!GetModuleFileNameW(NULL, dir, MAX_PATH))
        return 1;
    WCHAR *slash = wcsrchr(dir, L'\\');
    if (!slash)
        return 1;
    *slash = L'\0';

    WCHAR caller_cwd[MAX_PATH * 2];
    caller_cwd[0] = L'\0';
    GetCurrentDirectoryW(MAX_PATH, caller_cwd);

    if (!SetCurrentDirectoryW(dir)) {
        fatal(instance, L"Could not change to the KOReader directory.");
        return 1;
    }

    prepend_path(dir);
    set_ko_home_if_installed(dir);

    int argc = 0;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 1;

    WCHAR cmdline[KO_MAX_CMDLINE];
    build_cmdline(cmdline, KO_MAX_CMDLINE, dir, caller_cwd, argc, argv);
    LocalFree(argv);

    WCHAR rerun[KO_MAX_CMDLINE];
    rerun[0] = L'\0';
    wcat_quoted(rerun, KO_MAX_CMDLINE, dir);
    wcat(rerun, KO_MAX_CMDLINE, L"\\luajit.exe");
    wcat(rerun, KO_MAX_CMDLINE, L" ");
    wcat_quoted(rerun, KO_MAX_CMDLINE, L"reader.lua");

    DWORD code = spawn(dir, cmdline);
    if (code == (DWORD) -1) {
        fatal(instance, cmdline);
        return 1;
    }

    /* 85 means "restart me": drop the arguments, exactly like koreader.sh. */
    while (code == KO_RESTART_EXIT_CODE)
        code = spawn(dir, rerun);

    return (int) code;
}
