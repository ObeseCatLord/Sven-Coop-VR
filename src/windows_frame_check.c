#include "windows_frame_check.h"
#include "diagnostics.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static INIT_ONCE probe_once = INIT_ONCE_STATIC_INIT;
static SRWLOCK probe_lock = SRWLOCK_INIT;
static HANDLE probe_process, probe_log;
static bool requested;

static void poll_probe(void)
{
    if (!probe_process || WaitForSingleObject(probe_process, 0) == WAIT_TIMEOUT) return;

    DWORD status;
    if (GetExitCodeProcess(probe_process, &status)) {
        char line[80];
        int length = snprintf(line, sizeof(line), "\r\nSvenVR preflight exit status: %lu\r\n",
            (unsigned long)status);
        if (length > 0 && (size_t)length < sizeof(line)) {
            DWORD written;
            SetFilePointer(probe_log, 0, NULL, FILE_END);
            WriteFile(probe_log, line, (DWORD)length, &written, NULL);
        }
    }
    CloseHandle(probe_process);
    CloseHandle(probe_log);
    probe_process = probe_log = NULL;
}

static DWORD start_probe(const WCHAR *arguments)
{
    WCHAR directory[MAX_PATH], path[MAX_PATH], logfile[MAX_PATH], command[MAX_PATH + 80];
    DWORD length = GetModuleFileNameW(NULL, directory, MAX_PATH);
    if (!length) return GetLastError();
    if (length >= MAX_PATH) return ERROR_FILENAME_EXCED_RANGE;
    WCHAR *name = wcsrchr(directory, L'\\');
    if (!name) return ERROR_BAD_PATHNAME;
    name[1] = L'\0';
    if ((size_t)(name + 1 - directory) + sizeof(L"svenvr_xr_info.exe")/sizeof(WCHAR) > MAX_PATH)
        return ERROR_FILENAME_EXCED_RANGE;
    swprintf(path, MAX_PATH, L"%lssvenvr_xr_info.exe", directory);
    swprintf(logfile, MAX_PATH, L"%lsframe-check.log", directory);
    swprintf(command, MAX_PATH + 80, L"\"%ls\" %ls", path, arguments);

    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    HANDLE log = CreateFileW(logfile, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (log == INVALID_HANDLE_VALUE) return GetLastError();
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, &inherit,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD result = ERROR_SUCCESS;
    if (input == INVALID_HANDLE_VALUE) {
        result = GetLastError();
        CloseHandle(log);
        return result;
    }

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    LPPROC_THREAD_ATTRIBUTE_LIST attributes = size ? malloc(size) : NULL;
    if (!attributes) {
        result = ERROR_OUTOFMEMORY;
    } else if (InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
        HANDLE inherited[] = {log, input};
        if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            inherited, sizeof(inherited), NULL, NULL)) {
            STARTUPINFOEXW startup = {
                .StartupInfo = {.cb = sizeof(startup), .dwFlags = STARTF_USESTDHANDLES,
                    .hStdInput = input, .hStdOutput = log, .hStdError = log},
                .lpAttributeList = attributes
            };
            PROCESS_INFORMATION child;
            if (CreateProcessW(path, command, NULL, NULL, TRUE,
                CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT, NULL, directory, &startup.StartupInfo, &child)) {
                probe_process = child.hProcess;
                probe_log = log;
                CloseHandle(child.hThread);
            } else result = GetLastError();
        } else result = GetLastError();
        DeleteProcThreadAttributeList(attributes);
    } else result = GetLastError();

    free(attributes);
    CloseHandle(input);
    if (!probe_process) CloseHandle(log);
    return result;
}

static void frame_play_default(const char *name, const char *value)
{
    const char *setting = getenv(name);
    if ((!setting || !*setting) && _putenv_s(name, value))
        vr_log("SvenVR: could not set the Steam Frame default for %s\n", name);
}

static BOOL CALLBACK begin_frame_check(PINIT_ONCE once, PVOID parameter, PVOID *context)
{
    (void)once;
    (void)parameter;
    (void)context;
    const char *mode = getenv("SVENVR_FRAME_MODE");
    if (!mode || !*mode) return TRUE;
    if (!strcmp(mode, "play")) {
        frame_play_default("SVENVR_OPENXR", "1");
        frame_play_default("SVENVR_STEREO", "1");
        frame_play_default("SVENVR_GRAPHICS", "prefer-vulkan");
        frame_play_default("SVENVR_VULKAN_WORLD", "1");
        return TRUE;
    }
    requested = true;
    const WCHAR *arguments = NULL;
    if (!strcmp(mode, "vulkan")) arguments = L"--submit-vulkan-frame";
    else if (!strcmp(mode, "preflight")) arguments = L"--require-frame";
    else if (!strcmp(mode, "controllers")) arguments = L"--require-frame --check-controllers";
    else if (!strcmp(mode, "eye-tracking")) arguments = L"--require-frame --check-eye-tracking";
    if (!arguments) {
        vr_log("SvenVR: SVENVR_FRAME_MODE accepts play, preflight, controllers, eye-tracking, or vulkan\n");
        return TRUE;
    }
    DWORD result = start_probe(arguments);
    if (result != ERROR_SUCCESS)
        vr_log("SvenVR: could not start the Windows OpenXR probe (Win32 error %lu)\n", (unsigned long)result);
    else
        vr_log("SvenVR: running the Windows OpenXR probe, see frame-check.log\n");
    return TRUE;
}

bool vr_windows_frame_check(void)
{
    if (!InitOnceExecuteOnce(&probe_once, begin_frame_check, NULL, NULL) || !requested) return false;
    AcquireSRWLockExclusive(&probe_lock);
    poll_probe();
    ReleaseSRWLockExclusive(&probe_lock);
    return true;
}
