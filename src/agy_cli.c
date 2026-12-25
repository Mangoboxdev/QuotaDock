#include "agy_cli.h"
#include <stdio.h>
#include <stdlib.h>

/* Called by the single Antigravity worker only. The CLI can renew its own
   login. Never pass it credentials or start a model turn. */
JsonVal *agy_cli_usage(volatile LONG *cancel) {
    static ULONGLONG next_attempt;
    if (GetTickCount64() < next_attempt) return NULL;
    wchar_t appdata[MAX_PATH], exe[MAX_PATH * 2], command[MAX_PATH * 2 + 32];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, ARRAYSIZE(appdata));
    if (!n || n >= ARRAYSIZE(appdata)) return NULL;
    _snwprintf(exe, ARRAYSIZE(exe), L"%ls\\agy\\bin\\agy.exe", appdata);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) return NULL;
    next_attempt = GetTickCount64() + 180000;
    _snwprintf(command, ARRAYSIZE(command), L"\"%ls\" usage --json", exe);

    /* Do not inherit any other provider's handles. No console, stdin, logs
       or temporary output files, even when the CLI asks for a new login. */
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE read_end = NULL, write_end = NULL;
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (nul == INVALID_HANDLE_VALUE) return NULL;
    PROCESS_INFORMATION pi = {0};
    STARTUPINFOEXW si = {0};
    SIZE_T bytes = 0;
    bool started = false;
    if (CreatePipe(&read_end, &write_end, &sa, 65536) &&
        SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0)) {
        HANDLE handles[] = {nul, write_end};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow = SW_HIDE;
        si.StartupInfo.hStdInput = si.StartupInfo.hStdError = nul;
        si.StartupInfo.hStdOutput = write_end;
        InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
        si.lpAttributeList = malloc(bytes);
        if (si.lpAttributeList && InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes)) {
            if (UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          handles, sizeof(handles), NULL, NULL)) {
                started = CreateProcessW(exe, command, NULL, NULL, TRUE,
                    CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, appdata, &si.StartupInfo, &pi) != 0;
            }
            DeleteProcThreadAttributeList(si.lpAttributeList);
        }
        free(si.lpAttributeList);
    }
    CloseHandle(nul);
    if (write_end) CloseHandle(write_end);
    if (!started) {
        if (read_end) CloseHandle(read_end);
        return NULL;
    }
    CloseHandle(pi.hThread);
    ULONGLONG deadline = GetTickCount64() + 18000;
    char output[65536];
    DWORD used = 0;
    JsonVal *json = NULL;
    while (GetTickCount64() < deadline && !(cancel && InterlockedCompareExchange(cancel, 0, 0))) {
        DWORD wait = WaitForSingleObject(pi.hProcess, 80);
        DWORD available = 0, got = 0;
        if (PeekNamedPipe(read_end, NULL, 0, NULL, &available, NULL) && available) {
            if (available >= sizeof(output) - used ||
                !ReadFile(read_end, output + used, available, &got, NULL)) break;
            used += got;
        }
        if (wait == WAIT_OBJECT_0) {
            DWORD exit_code = 1;
            if (used && GetExitCodeProcess(pi.hProcess, &exit_code) && !exit_code) {
                output[used] = '\0';
                json = json_parse(output);
                if (json) next_attempt = GetTickCount64() + 60000;
            }
            break;
        }
        if (wait != WAIT_TIMEOUT) break;
    }
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, ERROR_CANCELLED);
        WaitForSingleObject(pi.hProcess, 500);
    }
    CloseHandle(pi.hProcess);
    CloseHandle(read_end);
    return json;
}
