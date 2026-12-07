#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "app/usertools.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct ec_tool_process {
    HANDLE child, job, out, err;
    bool stopping;
};

static void ec_tool_close_handle(HANDLE handle) {
    if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
}

static wchar_t *ec_tool_wide(UINT page, const char *text, int len, int *out_len) {
    DWORD flags = page == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    int n = len ? MultiByteToWideChar(page, flags, text, len, NULL, 0) : 0;
    if (len && !n) return NULL;
    wchar_t *out = malloc(((size_t)n + 1) * sizeof *out);
    if (!out) return NULL;
    if (n && MultiByteToWideChar(page, flags, text, len, out, n) != n) { free(out); return NULL; }
    out[n] = 0;
    if (out_len) *out_len = n;
    return out;
}

char *ec_tool_host_ansi(const char *text, size_t len, bool to_utf8, size_t *out_len) {
    if (len > INT_MAX) return NULL;
    int wide_len;
    wchar_t *wide = ec_tool_wide(to_utf8 ? CP_ACP : CP_UTF8, text, (int)len, &wide_len);
    if (!wide) return NULL;
    UINT page = to_utf8 ? CP_UTF8 : GetACP();
    BOOL replaced = FALSE;
    BOOL *used_default = page == CP_UTF8 || page == 54936 ? NULL : &replaced;
    DWORD flags = used_default ? WC_NO_BEST_FIT_CHARS : 0;
    int n = wide_len ? WideCharToMultiByte(page, flags, wide, wide_len, NULL, 0, NULL, used_default) : 0;
    char *out = (wide_len && !n) || replaced ? NULL : malloc((size_t)n + 1);
    if (out) {
        if (n && WideCharToMultiByte(page, flags, wide, wide_len, out, n, NULL, used_default) != n) {
            free(out);
            out = NULL;
        } else {
            out[n] = 0;
            *out_len = (size_t)n;
        }
    }
    free(wide);
    return out;
}

/* Quote for the CRT argv grammar. A run of backslashes doubles before a quote
 * or the end of the argument. CreateProcess uses a separate executable path. */
static bool ec_tool_quote(wchar_t *line, size_t cap, size_t *used, const wchar_t *arg) {
    size_t i = *used, n = wcslen(arg);
    if (i + n * 2 + 4 > cap) return false;
    if (i) line[i++] = L' ';
    line[i++] = L'"';
    while (*arg) {
        size_t slashes = 0;
        while (*arg == L'\\') { arg++; slashes++; }
        if (*arg == L'"' || !*arg) slashes = slashes * 2 + (*arg == L'"' ? 1u : 0u);
        while (slashes--) line[i++] = L'\\';
        if (*arg) line[i++] = *arg++;
    }
    line[i++] = L'"';
    line[i] = 0;
    *used = i;
    return true;
}

static wchar_t *ec_tool_command_line(const char *const *argv) {
    size_t used = 0, cap = 32767;
    wchar_t *line = malloc(cap * sizeof *line);
    if (!line) return NULL;
    for (int i = 0; argv[i]; i++) {
        wchar_t *arg = ec_tool_wide(CP_UTF8, argv[i], -1, NULL);
        bool ok = arg && ec_tool_quote(line, cap, &used, arg);
        free(arg);
        if (!ok) { free(line); return NULL; }
    }
    return line;
}

static HANDLE ec_tool_input(const char *text, size_t len, SECURITY_ATTRIBUTES *sa) {
    if (!len) return CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    wchar_t root[MAX_PATH], path[MAX_PATH + 64];
    DWORD size = GetTempPathW(MAX_PATH, root);
    if (!size || size >= MAX_PATH) return INVALID_HANDLE_VALUE;
    static LONG counter;
    for (int tries = 0; tries < 32; tries++) {
        LONG suffix = InterlockedIncrement(&counter);
        swprintf(path, sizeof path / sizeof path[0], L"%lsEditCraft-tool-%lu-%ld.tmp", root, GetCurrentProcessId(), suffix);
        HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_DELETE,
                                  sa, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) continue;
            return file;
        }
        while (len) {
            DWORD done, count = len > 65536 ? 65536 : (DWORD)len;
            if (!WriteFile(file, text, count, &done, NULL) || !done) break;
            text += done;
            len -= done;
        }
        if (!len && SetFilePointer(file, 0, NULL, FILE_BEGIN) == 0) {
            HANDLE child = NULL;
            if (DuplicateHandle(GetCurrentProcess(), file, GetCurrentProcess(), &child,
                                GENERIC_READ | SYNCHRONIZE, TRUE, 0)) {
                CloseHandle(file);
                return child;
            }
        }
        CloseHandle(file);
        return INVALID_HANDLE_VALUE;
    }
    return INVALID_HANDLE_VALUE;
}

static bool ec_tool_pipe(HANDLE *read_end, HANDLE *write_end, SECURITY_ATTRIBUTES *sa) {
    return CreatePipe(read_end, write_end, sa, 0) && SetHandleInformation(*read_end, HANDLE_FLAG_INHERIT, 0);
}

ec_tool_process *ec_tool_host_start(const char *const *argv, const char *cwd,
                                    ec_tool_mode mode, const char *input, size_t len,
                                    char *error, size_t cap) {
    bool capture = mode == EC_TOOL_CAPTURE || mode == EC_TOOL_FILTER;
    DWORD failure = ERROR_NOT_ENOUGH_MEMORY;
    wchar_t *command = NULL, *line = NULL, *folder = NULL;
    HANDLE in = NULL, out = NULL, err = NULL;
    void *attributes = NULL;
    bool initialized = false;
    ec_tool_process *p = calloc(1, sizeof *p);
    STARTUPINFOEXW startup = { 0 };
    PROCESS_INFORMATION child;
    if (!p) goto cleanup;
    if (!argv || !argv[0]) { failure = ERROR_INVALID_PARAMETER; goto cleanup; }
    command = ec_tool_wide(CP_UTF8, argv[0], -1, NULL);
    line = ec_tool_command_line(argv);
    folder = cwd ? ec_tool_wide(CP_UTF8, cwd, -1, NULL) : NULL;
    if (!command || !line || (cwd && !folder)) { failure = ERROR_INVALID_PARAMETER; goto cleanup; }
    bool drive = command[0] && command[1] == L':' && (command[2] == L'\\' || command[2] == L'/');
    bool unc = (command[0] == L'\\' || command[0] == L'/') && (command[1] == L'\\' || command[1] == L'/');
    if (!drive && !unc) { failure = ERROR_BAD_PATHNAME; goto cleanup; }
    const wchar_t *name = command;
    for (const wchar_t *c = command; *c; c++) if (*c == L'\\' || *c == L'/') name = c + 1;
    if (_wcsicmp(name, L"cmd.exe") == 0 || _wcsicmp(name, L"cmd") == 0) {
        failure = ERROR_BAD_EXE_FORMAT;
        goto cleanup;
    }
    startup.StartupInfo.cb = capture ? sizeof startup : sizeof startup.StartupInfo;
    if (capture) {
        SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
        in = ec_tool_input(input, mode == EC_TOOL_FILTER ? len : 0, &sa);
        if (in == INVALID_HANDLE_VALUE || !ec_tool_pipe(&p->out, &out, &sa) ||
            (mode == EC_TOOL_FILTER && !ec_tool_pipe(&p->err, &err, &sa))) {
            failure = GetLastError();
            goto cleanup;
        }
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
        attributes = malloc(bytes);
        if (!attributes) goto cleanup;
        startup.lpAttributeList = attributes;
        initialized = InitializeProcThreadAttributeList(attributes, 1, 0, &bytes) != FALSE;
        HANDLE handles[] = { in, out, err };
        if (!initialized || !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                        handles, (err ? 3u : 2u) * sizeof handles[0], NULL, NULL)) {
            failure = GetLastError();
            goto cleanup;
        }
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = in;
        startup.StartupInfo.hStdOutput = out;
        startup.StartupInfo.hStdError = err ? err : out;
    }
    if (mode == EC_TOOL_HIDDEN) {
        startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = SW_HIDE;
    }
    DWORD flags = capture ? EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED :
                  mode == EC_TOOL_HIDDEN ? CREATE_NO_WINDOW : CREATE_NEW_CONSOLE;
    if (!CreateProcessW(command, line, NULL, NULL, capture, flags, NULL, folder, &startup.StartupInfo, &child)) {
        failure = GetLastError();
        goto cleanup;
    }
    p->child = child.hProcess;
    if (capture) {
        /* A job lets Stop include descendants. Some launch environments may
         * already impose a job policy, so retain direct-child cancellation. */
        p->job = CreateJobObjectW(NULL, NULL);
        if (p->job && !AssignProcessToJobObject(p->job, p->child)) {
            CloseHandle(p->job);
            p->job = NULL;
        }
        if (ResumeThread(child.hThread) == (DWORD)-1) {
            failure = GetLastError();
            CloseHandle(child.hThread);
            ec_tool_host_stop(p);
            goto cleanup;
        }
    }
    CloseHandle(child.hThread);
    failure = 0;
cleanup:
    if (initialized) DeleteProcThreadAttributeList(attributes);
    free(attributes);
    ec_tool_close_handle(in); ec_tool_close_handle(out); ec_tool_close_handle(err);
    free(command); free(line); free(folder);
    if (failure) {
        if (error && cap) snprintf(error, cap, "Could not start the tool (Windows error %lu).", failure);
        ec_tool_host_free(p);
        return NULL;
    }
    return p;
}

static void ec_tool_drain(HANDLE *pipe, bool exited, ec_tool_output_fn output, void *user, bool diagnostic) {
    char bytes[8192];
    for (int i = 0; *pipe && i < 16; i++) {
        DWORD ready, done;
        if (PeekNamedPipe(*pipe, NULL, 0, NULL, &ready, NULL)) {
            if (!ready && !exited) return;
            if (ready && ReadFile(*pipe, bytes, ready > sizeof bytes ? (DWORD)sizeof bytes : ready, &done, NULL) && done) {
                if (output) output(user, bytes, (size_t)done, diagnostic);
                continue;
            }
        }
        CloseHandle(*pipe);
        *pipe = NULL;
    }
}

bool ec_tool_host_poll(ec_tool_process *p, ec_tool_output_fn output, void *user,
                       unsigned long *exit_code) {
    bool exited = WaitForSingleObject(p->child, 0) != WAIT_TIMEOUT;
    ec_tool_drain(&p->out, exited, output, user, false);
    ec_tool_drain(&p->err, exited, output, user, true);
    if (!exited || p->out || p->err) return false;
    DWORD code;
    if (!GetExitCodeProcess(p->child, &code)) code = 1;
    if (exit_code) *exit_code = code;
    return true;
}

void ec_tool_host_stop(ec_tool_process *p) {
    if (!p || !p->child) return;
    p->stopping = (p->job && TerminateJobObject(p->job, 1)) || TerminateProcess(p->child, 1);
}

void ec_tool_host_free(ec_tool_process *p) {
    if (!p) return;
    if (p->stopping) WaitForSingleObject(p->child, 2000);  /* release any files held by the stopped child */
    ec_tool_close_handle(p->out); ec_tool_close_handle(p->err);
    ec_tool_close_handle(p->job); ec_tool_close_handle(p->child);
    free(p);
}
