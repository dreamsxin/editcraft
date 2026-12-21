/* ec_host for Windows: the system code page, the configuration directory,
 * the command line, a font for the scripts the built-in fonts lack, and
 * printing. */
#include "app/host.h"
#include "core/ec_doc.h"
#include "core/ec_font.h"

#include <windows.h>
#include <objbase.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>

#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t *ec_wide_path(const char *path) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide = n > 0 ? malloc((size_t)n * sizeof *wide) : NULL;
    if (wide) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, n);
    return wide;
}

static char *ec_utf8_path(const wchar_t *wide) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, NULL, 0, NULL, NULL);
    char *path = n > 0 ? malloc((size_t)n) : NULL;
    if (path) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, path, n, NULL, NULL);
    return path;
}

static FILE *ec_open_utf8(const char *path, const char *mode) {
    wchar_t *wide = ec_wide_path(path);
    FILE *file = wide ? _wfopen(wide, mode[0] == 'r' ? L"rb" : L"wb") : NULL;
    free(wide);
    return file;
}

char *ec_host_private_temp_dir(void) {
    wchar_t parent[MAX_PATH + 1], name[40], path[MAX_PATH + 64];
    DWORD n = GetTempPathW((DWORD)(sizeof parent / sizeof *parent), parent);
    GUID id;
    PSECURITY_DESCRIPTOR security = NULL;
    if (!n || n >= sizeof parent / sizeof *parent || FAILED(CoCreateGuid(&id)) ||
        !StringFromGUID2(&id, name, (int)(sizeof name / sizeof *name))) return NULL;
    if (swprintf(path, sizeof path / sizeof *path, L"%lsEditCraft-%ls", parent, name) < 0) return NULL;
    /* Inherit these permissions into snapshots. OW means the object's owner. */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;OICI;FA;;;OW)(A;OICI;FA;;;SY)",
                                                               SDDL_REVISION_1, &security, NULL)) return NULL;
    SECURITY_ATTRIBUTES attributes = { sizeof attributes, security, FALSE };
    bool created = CreateDirectoryW(path, &attributes) != 0;
    LocalFree(security);
    if (!created) return NULL;
    char *result = ec_utf8_path(path);
    if (!result) RemoveDirectoryW(path);
    return result;
}

bool ec_host_remove_dir(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    bool removed = wide && RemoveDirectoryW(wide) != 0;
    free(wide);
    return removed;
}

char *ec_host_system_curl(void) {
    wchar_t path[MAX_PATH + 16];
    unsigned n = GetSystemDirectoryW(path, MAX_PATH);
    if (!n || n >= MAX_PATH) return NULL;
    wcscpy(path + n, L"\\curl.exe");
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY) ? ec_utf8_path(path) : NULL;
}

bool ec_host_make_dir(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    bool ok = wide && (CreateDirectoryW(wide, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    DWORD attr = wide ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
    free(wide);
    return ok && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

/* MoveFileEx with the patience a scanner asks for: one may hold a file that was
 * just written, or the one it goes over, a moment without sharing delete. The
 * errors waited for are those that go away by themselves; the others are the
 * caller's at once (a destination that is there, when it is not replaced). */
static bool ec_move_file(const wchar_t *from, const wchar_t *to, DWORD flags, bool replacing) {
    for (int attempt = 0; ; attempt++) {
        DWORD error;
        if (MoveFileExW(from, to, flags)) return true;
        error = GetLastError();
        if (attempt >= 7 || !(error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || (replacing && error == ERROR_ACCESS_DENIED))) return false;
        Sleep(15);
    }
}

bool ec_host_publish(const char *path, const char *temp, const char *data, size_t len, bool replace) {
    wchar_t *dest = ec_wide_path(path), *stage = ec_wide_path(temp);
    FILE *out = dest && stage ? _wfopen(stage, L"wbx") : NULL;
    bool ok = false;
    if (out) {
        ok = fwrite(data, 1, len, out) == len;
        if (fclose(out) != 0) ok = false;
        if (ok) ok = ec_move_file(stage, dest, replace ? MOVEFILE_REPLACE_EXISTING : 0, replace);
        if (!ok) DeleteFileW(stage);
    }
    free(dest);
    free(stage);
    return ok;
}

bool ec_host_exists(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    bool ok = wide && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
    free(wide);
    return ok;
}

bool ec_host_rename(const char *from, const char *to) {
    wchar_t *a = ec_wide_path(from), *b = ec_wide_path(to);
    bool ok = a && b && ec_move_file(a, b, 0, false);   /* without MOVEFILE_REPLACE_EXISTING: a file that is there stays */
    free(a);
    free(b);
    return ok;
}

FILE *ec_host_open_write(const char *path) { return ec_open_utf8(path, "wb"); }

bool ec_host_replace(const char *from, const char *to) {
    wchar_t *a = ec_wide_path(from), *b = ec_wide_path(to);
    bool ok = false;
    if (a && b) ok = ec_move_file(a, b, MOVEFILE_REPLACE_EXISTING, true);   /* atomic, and it waits for a scanner */
    free(a);
    free(b);
    return ok;
}

bool ec_host_remove(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    bool ok = wide && DeleteFileW(wide) != 0;
    free(wide);
    return ok;
}

/* ---------------------------------------------------------- full screen ---- */

bool ec_host_can_full_screen(void) { return true; }

static WINDOWPLACEMENT ec_window;      /* where and how the window was before it covered the screen */
static bool ec_window_saved;

void ec_host_full_screen(void *window, bool on) {
    HWND w = (HWND)window;
    MONITORINFO monitor;
    DWORD style;
    if (!w) return;
    style = (DWORD)GetWindowLongPtrW(w, GWL_STYLE);
    if (on) {
        memset(&monitor, 0, sizeof monitor);
        monitor.cbSize = sizeof monitor;
        if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        if (!ec_window_saved) {                     /* taken once, so that switching it on again is no change */
            memset(&ec_window, 0, sizeof ec_window);
            ec_window.length = sizeof ec_window;
            ec_window_saved = GetWindowPlacement(w, &ec_window) != 0;
        }
        SetWindowLongPtrW(w, GWL_STYLE, (LONG_PTR)(style & ~WS_OVERLAPPEDWINDOW));
        SetWindowPos(w, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
                     monitor.rcMonitor.right - monitor.rcMonitor.left, monitor.rcMonitor.bottom - monitor.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrW(w, GWL_STYLE, (LONG_PTR)(style | WS_OVERLAPPEDWINDOW));
        if (ec_window_saved) SetWindowPlacement(w, &ec_window);
        else SetWindowPos(w, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        ec_window_saved = false;
    }
}

/* ------------------------------------------- the window and its files ---- */

bool ec_host_can_stay_on_top(void) { return true; }

bool ec_host_stay_on_top(void *window, bool on) {
    HWND w = (HWND)window;
    return IsWindow(w) && SetWindowPos(w, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER) != 0;
}

/* Use a hidden top-level window, not a message-only window: it must receive
 * the TaskbarCreated broadcast when Explorer restarts. The CUI window keeps
 * its own window procedure. Only the UI thread touches these handles. */
#define EC_TRAY_MESSAGE (WM_APP + 0x51)
#define EC_TRAY_ID 1

static HWND ec_tray_window;
static HWND ec_tray_owner;     /* non-NULL only while the icon stands for the window */
static UINT ec_tray_created;

static bool ec_tray_notify(HWND hwnd, DWORD action) {
    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof nid);
    nid.cbSize = sizeof nid;
    nid.hWnd = hwnd;
    nid.uID = EC_TRAY_ID;
    if (action != NIM_DELETE) {
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = EC_TRAY_MESSAGE;
        nid.hIcon = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
        if (!nid.hIcon) nid.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
        if (!nid.hIcon) return false;
        wcscpy(nid.szTip, L"EditCraft: click to show the window again");
    }
    return Shell_NotifyIconW(action, &nid) != FALSE;
}

/* Detach before calling into the shell or showing the owner: both can
 * dispatch messages. Even if the shell is gone, bring the window back. */
static bool ec_tray_detach(HWND hwnd, bool restore) {
    HWND owner = ec_tray_owner;
    bool shown = true;
    ec_tray_owner = NULL;
    if (!owner) return true;
    if (restore) {
        if (IsWindow(owner)) {
            ShowWindow(owner, IsIconic(owner) ? SW_RESTORE : SW_SHOW);
            if (!IsWindowVisible(owner))
                SetWindowPos(owner, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW);
        }
        shown = IsWindowVisible(owner) != FALSE;
        if (shown) SetForegroundWindow(owner);
        else if (IsWindow(owner) && hwnd == ec_tray_window) {
            ec_tray_owner = owner;   /* leave the icon available for another attempt */
            return false;
        }
    }
    return ec_tray_notify(hwnd, NIM_DELETE) && shown;
}

static bool ec_tray_close(bool restore) {
    HWND hwnd = ec_tray_window;
    bool removed;
    if (!hwnd) return true;
    removed = ec_tray_detach(hwnd, restore);
    if (hwnd == ec_tray_window && !ec_tray_owner && !DestroyWindow(hwnd)) return false;
    return removed;
}

static LRESULT CALLBACK ec_tray_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (hwnd == ec_tray_window) {
        if (msg == WM_DESTROY) {
            ec_tray_window = NULL;
            ec_tray_detach(hwnd, true);   /* unexpected destruction: do not strand the owner */
        } else if (msg == EC_TRAY_MESSAGE) {
            if (wp == EC_TRAY_ID && ec_tray_owner && (lp == WM_LBUTTONUP || lp == WM_RBUTTONUP))
                ec_tray_close(true);
            return 0;
        } else if (ec_tray_created && msg == ec_tray_created && ec_tray_owner) {
            /* A repeated broadcast can find the icon still present. */
            if (!ec_tray_notify(hwnd, NIM_ADD) && !ec_tray_notify(hwnd, NIM_MODIFY)) ec_tray_close(true);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool ec_tray_create(void) {
    static ATOM tray_class;
    HINSTANCE instance = GetModuleHandleW(NULL);
    if (!ec_tray_created) ec_tray_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (!instance || !ec_tray_created) return false;
    if (!tray_class) {
        WNDCLASSW cls;
        memset(&cls, 0, sizeof cls);
        cls.lpfnWndProc = ec_tray_proc;
        cls.hInstance = instance;
        cls.lpszClassName = L"EditCraftTray";
        tray_class = RegisterClassW(&cls);
        if (!tray_class) return false;
    }
    ec_tray_window = CreateWindowExW(WS_EX_TOOLWINDOW, (LPCWSTR)MAKEINTATOM(tray_class), L"", WS_OVERLAPPED,
                                     0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!ec_tray_window) return false;
    /* Explorer may be running at a lower integrity level than the editor. */
    return ChangeWindowMessageFilterEx(ec_tray_window, ec_tray_created, MSGFLT_ALLOW, NULL) &&
           ChangeWindowMessageFilterEx(ec_tray_window, EC_TRAY_MESSAGE, MSGFLT_ALLOW, NULL);
}

bool ec_host_can_tray(void) { return true; }

bool ec_host_tray(void *window, bool on) {
    HWND w = (HWND)window;
    if (!on) {
        if (w && ec_tray_owner && w != ec_tray_owner) return false;
        return ec_tray_close(w != NULL);   /* no owner requested at shutdown */
    }
    if (!IsWindow(w)) return false;
    if (ec_tray_owner) return w == ec_tray_owner;
    if (ec_tray_window || !ec_tray_create()) {
        ec_tray_close(false);
        return false;
    }
    /* The shell call can pump messages, including destruction of the helper.
     * A timeout can also leave an icon behind despite a failed NIM_ADD. */
    if (!ec_tray_notify(ec_tray_window, NIM_ADD) || !ec_tray_window) {
        if (ec_tray_window) ec_tray_notify(ec_tray_window, NIM_DELETE);
        ec_tray_close(false);
        return false;
    }
    ec_tray_owner = w;
    ShowWindow(w, SW_HIDE);   /* return value describes the previous visibility */
    if (!IsWindow(w) || IsWindowVisible(w) || ec_tray_owner != w) {
        ec_tray_close(false);
        return false;
    }
    return true;
}

static wchar_t *ec_wide_full_path(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    DWORD n = wide ? GetFullPathNameW(wide, 0, NULL, NULL) : 0;
    wchar_t *full = n ? malloc((size_t)n * sizeof *full) : NULL;
    DWORD used = full ? GetFullPathNameW(wide, n, full, NULL) : 0;
    free(wide);
    if (!used || used >= n) { free(full); return NULL; }
    return full;
}

bool ec_host_file_properties(void *window, const char *path) {
    wchar_t *full;
    bool shown = false;
    if (!path || !*path || (window && !IsWindow((HWND)window))) return false;
    full = ec_wide_full_path(path);   /* SHOP_FILEPATH requires a fully qualified name */
    if (!full) return false;
    if (SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        shown = SHObjectProperties((HWND)window, SHOP_FILEPATH, full, NULL) != FALSE;
        CoUninitialize();
    }
    free(full);
    return shown;
}

struct ec_host_lock { HANDLE handle; };

ec_host_lock *ec_host_lock_file(const char *path) {
    wchar_t *wide = path && *path ? ec_wide_path(path) : NULL;
    HANDLE handle = wide ? CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    ec_host_lock *lock;
    BY_HANDLE_FILE_INFORMATION info;
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(handle);
        return NULL;
    }
    lock = (ec_host_lock *)malloc(sizeof *lock);
    if (!lock) { CloseHandle(handle); return NULL; }
    lock->handle = handle;
    return lock;
}

void ec_host_unlock(ec_host_lock *lock) {
    if (!lock) return;
    CloseHandle(lock->handle);
    free(lock);
}

bool ec_host_open_url(const char *url) {
    wchar_t *wide = ec_wide_path(url);
    HINSTANCE opened = wide ? ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) : (HINSTANCE)0;
    free(wide);
    return (INT_PTR)opened > 32;                    /* as ShellExecute reports success */
}

bool ec_host_run_program(const char *program, const char *argument) {
    wchar_t *arg = argument ? ec_wide_path(argument) : NULL, *exe = NULL, *parameters = NULL;
    HINSTANCE run;
    if (!arg) return false;
    if (program && *program) {
        exe = ec_wide_path(program);
        if (!exe) { free(arg); return false; }
        parameters = arg;
        if (wcschr(arg, L' ')) {                    /* an argument with a blank in it is still one word to the browser */
            size_t n = wcslen(arg);
            parameters = (wchar_t *)malloc((n + 3) * sizeof *parameters);
            if (parameters) {
                parameters[0] = L'"';
                wmemcpy(parameters + 1, arg, n);
                parameters[n + 1] = L'"';
                parameters[n + 2] = 0;
            } else parameters = arg;
        }
    }
    run = ShellExecuteW(NULL, L"open", exe ? exe : arg, exe ? parameters : NULL, NULL, SW_SHOWNORMAL);
    if (parameters != arg) free(parameters);
    free(exe);
    free(arg);
    return (INT_PTR)run > 32;
}

size_t ec_host_drives(ec_host_drive *out, size_t cap) {
    DWORD letters = GetLogicalDrives();
    size_t n = 0;
    for (int letter = 0; letter < EC_HOST_DRIVES_MAX && n < cap; letter++) {
        wchar_t root[4] = { (wchar_t)(L'A' + letter), L':', L'\\', 0 };
        WCHAR name[64];
        UINT kind = GetDriveTypeW(root);
        if (!(letters & (1u << letter)) || kind == DRIVE_NO_ROOT_DIR || kind == DRIVE_UNKNOWN) continue;   /* no medium in it */
        memset(&out[n], 0, sizeof out[n]);
        snprintf(out[n].root, sizeof out[n].root, "%c:\\", 'A' + letter);
        /* asking a removable drive with no medium in it for its name can take a while */
        if (kind != DRIVE_REMOVABLE && GetVolumeInformationW(root, name, (DWORD)(sizeof name / sizeof *name), NULL, NULL, NULL, NULL, 0) && name[0]) {
            char *label = ec_utf8_path(name);
            if (label) snprintf(out[n].label, sizeof out[n].label, "%s", label);
            free(label);
        }
        n++;
    }
    return n;
}

FILE *ec_host_open_read(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    HANDLE h = wide ? CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    int fd;
    FILE *file;
    free(wide);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
    if (fd < 0) { CloseHandle(h); return NULL; }
    file = _fdopen(fd, "rb");
    if (!file) _close(fd);
    return file;
}

char *ec_host_full_path(const char *path) {
    wchar_t *full = ec_wide_full_path(path);
    char *result = full ? ec_utf8_path(full) : NULL;
    free(full);
    return result;
}

bool ec_host_list(const char *folder, ec_host_entry_fn entry, void *user) {
    size_t n = strlen(folder);
    char *glob = malloc(n + 3);
    wchar_t *wide;
    WIN32_FIND_DATAW data;
    HANDLE search;
    bool ok = true;
    if (!glob) return false;
    snprintf(glob, n + 3, "%s%s*", folder, n && (folder[n-1] == '/' || folder[n-1] == '\\') ? "" : "\\");
    wide = ec_wide_path(glob);
    free(glob);
    if (!wide) return false;
    search = FindFirstFileW(wide, &data);
    if (search == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        free(wide);
        return error == ERROR_FILE_NOT_FOUND;
    }
    free(wide);
    for (;;) {
        DWORD attr = data.dwFileAttributes;
        if (!(attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) &&
            wcscmp(data.cFileName, L".") != 0 && wcscmp(data.cFileName, L"..") != 0) {
            char *name = ec_utf8_path(data.cFileName);
            bool more;
            if (!name) { ok = false; break; }
            more = entry(name, (attr & FILE_ATTRIBUTE_DIRECTORY) != 0, user);
            free(name);
            if (!more) break;
        }
        if (!FindNextFileW(search, &data)) { ok = GetLastError() == ERROR_NO_MORE_FILES; break; }
    }
    FindClose(search);
    return ok;
}

/* ------------------------------------------- the system code page ---- */
/* A file that is not UTF-8 is taken to be in the code page of the system:
 * GBK or Big5 where those are the system's, and so on. */

static bool ec_to_utf8(const char *src, size_t len, char **out, size_t *out_len) {
    int wide = MultiByteToWideChar(CP_ACP, 0, src, (int)len, NULL, 0);
    int bytes;
    wchar_t *w;
    char *u = NULL;
    if (wide <= 0) return false;
    w = (wchar_t *)malloc((size_t)wide * sizeof *w);
    if (!w) return false;
    MultiByteToWideChar(CP_ACP, 0, src, (int)len, w, wide);
    bytes = WideCharToMultiByte(CP_UTF8, 0, w, wide, NULL, 0, NULL, NULL);
    u = (char *)malloc((size_t)bytes + 1);
    if (u) {
        WideCharToMultiByte(CP_UTF8, 0, w, wide, u, bytes, NULL, NULL);
        u[bytes] = 0;
        *out = u;
        *out_len = (size_t)bytes;
    }
    free(w);
    return u != NULL;
}

static bool ec_from_utf8(const char *src, size_t len, char **out, size_t *out_len) {
    int wide = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, (int)len, NULL, 0);
    int bytes;
    BOOL used = FALSE;
    wchar_t *w;
    char *a = NULL;
    if (wide <= 0) return false;
    w = (wchar_t *)malloc((size_t)wide * sizeof *w);
    if (!w) return false;
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, (int)len, w, wide);
    bytes = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w, wide, NULL, 0, NULL, &used);
    if (bytes > 0 && !used) {                /* a character the code page has no exact form for: refuse, the file would come back changed */
        a = (char *)malloc((size_t)bytes + 1);
        if (a) {
            WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w, wide, a, bytes, NULL, NULL);
            a[bytes] = 0;
            *out = a;
            *out_len = (size_t)bytes;
        }
    }
    free(w);
    return a != NULL;
}

void ec_host_init(void) {
    ec_io_set_file_opener(ec_open_utf8);
    ec_io_set_system_codec(ec_to_utf8, ec_from_utf8);
}

/* ------------------------------------------------- wide and UTF-8 ---- */
static wchar_t *ec_wide(const char *utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (w) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    return w;
}

static char *ec_utf8(const wchar_t *w) {
    int n;
    char *u;
    if (!w) return NULL;
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    u = (char *)malloc((size_t)n);
    if (u) WideCharToMultiByte(CP_UTF8, 0, w, -1, u, n, NULL, NULL);
    return u;
}

static bool ec_is_dir(const char *utf8) {
    wchar_t *w = ec_wide(utf8);
    DWORD attr;
    bool ok = false;
    if (!w) return false;
    attr = GetFileAttributesW(w);
    ok = attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    free(w);
    return ok;
}

char *ec_host_config_dir(const char *program) {
    static const wchar_t name[] = L"\\EditCraft";
    char *out = NULL;
    if (program) {                           /* a `config` directory next to the program: the portable way */
        size_t n = strlen(program);
        while (n && program[n - 1] != '\\' && program[n - 1] != '/') n--;
        if (n && n + 7 <= 1024) {
            char *side = (char *)malloc(n + 7);
            if (side) {
                memcpy(side, program, n);
                memcpy(side + n, "config", 7);
                if (ec_is_dir(side)) return side;
                free(side);
            }
        }
    }
    {
        const wchar_t *appdata = _wgetenv(L"APPDATA");
        wchar_t wide[900];
        if (appdata && *appdata) {
            _snwprintf(wide, 900, L"%ls%ls", appdata, name);
            wide[899] = 0;
            CreateDirectoryW(wide, NULL);    /* it may be there already */
            out = ec_utf8(wide);
        }
    }
    return out;
}

char **ec_host_args(int argc, char **argv) {
    int count = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &count);
    char **out;
    (void)argc;
    (void)argv;
    if (!wide || count <= 0) return NULL;
    out = (char **)calloc((size_t)count + 1, sizeof *out);
    if (out) {
        for (int i = 0; i < count; i++) {
            out[i] = ec_utf8(wide[i]);
            if (!out[i]) { for (int k = 0; k < i; k++) free(out[k]); free(out); out = NULL; break; }
        }
    }
    LocalFree(wide);
    return out;
}

char *ec_host_exe_dir(void) {
    wchar_t wide[1024];
    char *u, *slash;
    DWORD n = GetModuleFileNameW(NULL, wide, 1024);
    if (n == 0 || n >= 1024) return strdup(".");
    u = ec_utf8(wide);
    if (!u) return NULL;
    slash = strrchr(u, '\\');
    if (slash) *slash = '\0';
    return u;
}

int ec_host_font(cui_ctx *ui) {
    static const char *const fonts[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",       /* Microsoft YaHei */
        "C:\\Windows\\Fonts\\msyh.ttf",
        "C:\\Windows\\Fonts\\simsun.ttc",     /* SimSun: its Latin and its Chinese are both on a fixed grid */
        "C:\\Windows\\Fonts\\simhei.ttf",
        "C:\\Windows\\Fonts\\meiryo.ttc",     /* Japanese */
        "C:\\Windows\\Fonts\\msgothic.ttc",
        "C:\\Windows\\Fonts\\malgun.ttf",     /* Korean */
        "C:\\Windows\\Fonts\\yugothr.ttc",
    };
    for (size_t i = 0; i < sizeof fonts / sizeof fonts[0]; i++) {
        FILE *f = fopen(fonts[i], "rb");
        cui_font font;
        if (!f) continue;
        fclose(f);
        font = cui_font_load_file(ui, fonts[i]);
        if (font < 0) continue;
        cui_font_add_fallback(ui, CUI_FONT_MONO, font);      /* the editor */
        cui_font_add_fallback(ui, CUI_FONT_BODY, font);      /* the interface */
        cui_font_add_fallback(ui, CUI_FONT_MEDIUM, font);
        return font;
    }
    return -1;
}

/* --------------------------------------------- the font files ---- */
/* Where the system keeps them: the Fonts folder of Windows, and the one the
 * user's own fonts are put in. A font registered from somewhere else is not
 * seen here. */

typedef struct {
    ec_host_font_fn entry;
    void *user;
    const char *folder;
} ec_font_sink;

static bool ec_font_file(const char *name, bool directory, void *user) {
    ec_font_sink *sink = (ec_font_sink *)user;
    size_t n = strlen(name), f = strlen(sink->folder);
    char *path;
    bool more;
    if (directory || n < 5) return true;
    if (_stricmp(name + n - 4, ".ttf") != 0 && _stricmp(name + n - 4, ".otf") != 0 &&
        _stricmp(name + n - 4, ".ttc") != 0 && _stricmp(name + n - 4, ".otc") != 0) return true;
    path = (char *)malloc(f + n + 2);
    if (!path) return false;
    memcpy(path, sink->folder, f);
    path[f] = '\\';
    memcpy(path + f + 1, name, n + 1);
    more = sink->entry(path, sink->user);
    free(path);
    return more;
}

/* The files of `%parent%\%leaf%`, each by its full path */
static void ec_font_folder(const wchar_t *parent, const wchar_t *leaf, ec_font_sink *sink) {
    size_t n = wcslen(parent) + wcslen(leaf) + 2;
    wchar_t *wide = (wchar_t *)malloc(n * sizeof *wide);
    char *folder;
    if (!wide) return;
    _snwprintf(wide, n, L"%ls\\%ls", parent, leaf);
    wide[n - 1] = 0;
    folder = ec_utf8_path(wide);
    free(wide);
    if (!folder) return;
    sink->folder = folder;
    ec_host_list(folder, ec_font_file, sink);
    free(folder);
}

void ec_host_font_files(ec_host_font_fn entry, void *user) {
    ec_font_sink sink = { entry, user, NULL };
    wchar_t windows[MAX_PATH], local[MAX_PATH];
    DWORD n = GetWindowsDirectoryW(windows, MAX_PATH);
    if (n > 0 && n < MAX_PATH) ec_font_folder(windows, L"Fonts", &sink);
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (n > 0 && n < MAX_PATH) ec_font_folder(local, L"Microsoft\\Windows\\Fonts", &sink);
}

/* ------------------------------------------------ dates and times ---- */
/* What the user's locale says: the words a date is written with, and the
 * formats the system shows dates and times in. */

C_ASSERT(LOCALE_SMONTHNAME12 - LOCALE_SMONTHNAME1 == 11);
C_ASSERT(LOCALE_SABBREVMONTHNAME12 - LOCALE_SABBREVMONTHNAME1 == 11);
C_ASSERT(LOCALE_SDAYNAME7 - LOCALE_SDAYNAME1 == 6);
C_ASSERT(LOCALE_SABBREVDAYNAME7 - LOCALE_SABBREVDAYNAME1 == 6);

enum { EC_LOCALE_MAX = 256, EC_PICTURE_MAX = 160 };

/* `wide` in UTF-8 in `out`. A string too long for the room is cut at the end
 * of a character, not between the two halves of a pair. */
static void ec_utf8_clip(const wchar_t *wide, char *out, size_t cap) {
    size_t n = wcslen(wide);
    if (!cap) return;
    out[0] = 0;
    while (n) {
        if (WideCharToMultiByte(CP_UTF8, 0, wide, (int)n + 1, out, (int)cap, NULL, NULL) > 0) return;   /* the terminator included */
        n--;                                        /* the last character off */
        if (n && wide[n - 1] >= 0xD800 && wide[n - 1] <= 0xDBFF) n--;   /* which leaves the first half of a pair on its own */
    }
}

/* a string of the user's locale by its number */
static void ec_locale(LCTYPE type, char *out, size_t cap) {
    wchar_t wide[EC_LOCALE_MAX];
    int n = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, type, wide, EC_LOCALE_MAX);
    out[0] = 0;
    if (n > 1 && n <= EC_LOCALE_MAX) ec_utf8_clip(wide, out, cap);
}

bool ec_host_dt_names(ec_dt_names *names) {
    static const int months = 12, days = 7;
    wchar_t wide[EC_LOCALE_MAX];
    int n, i;
    memset(names, 0, sizeof *names);
    for (i = 0; i < months; i++) ec_locale((LCTYPE)(LOCALE_SMONTHNAME1 + i), names->month[i], sizeof names->month[i]);
    for (i = 0; i < months; i++) ec_locale((LCTYPE)(LOCALE_SABBREVMONTHNAME1 + i), names->month_short[i], sizeof names->month_short[i]);
    for (i = 0; i < days; i++) {                     /* the system numbers the days from Monday; the structure starts with Sunday */
        ec_locale((LCTYPE)(LOCALE_SDAYNAME1 + (i + 6) % 7), names->weekday[i], sizeof names->weekday[i]);
        ec_locale((LCTYPE)(LOCALE_SABBREVDAYNAME1 + (i + 6) % 7), names->weekday_short[i], sizeof names->weekday_short[i]);
    }
    ec_locale(LOCALE_SAM, names->am, sizeof names->am);
    ec_locale(LOCALE_SPM, names->pm, sizeof names->pm);
    n = GetCalendarInfoEx(LOCALE_NAME_USER_DEFAULT, CAL_GREGORIAN, NULL, CAL_SERASTRING, wide, EC_LOCALE_MAX, NULL);
    if (n > 1 && n <= EC_LOCALE_MAX) ec_utf8_clip(wide, names->era, sizeof names->era);
    return names->month[0][0] && names->weekday[0][0];
}

/* The picture of a date or a time as Windows writes it ("yyyy/M/d",
 * "yyyy'年'M'月'd'日'", "H:mm:ss"), in the macros of ec_dt_expand: the
 * letters of a field go inside ( ) after a $, any number of g is the era,
 * the text between quotes is the text (a doubled quote is one quote), and the
 * other characters stand as they are, the separators among them. */
static void ec_picture(const wchar_t *wide, char *out, size_t cap) {
    static const wchar_t letters[] = L"dMyhHmst";
    wchar_t macros[EC_PICTURE_MAX];
    size_t n = 0, i = 0, run, k;
    wchar_t quote = 0;
    while (wide[i] && n + 12 < EC_PICTURE_MAX) {     /* room for the longest piece: a field's letters between $( and ) */
        wchar_t c = wide[i];
        if (quote) {
            if (c == quote) {
                i++;
                if (wide[i] == quote) { macros[n++] = quote; i++; }
                else quote = 0;
            } else macros[n++] = wide[i++];          /* text between the quotes */
        } else if (c == L'\'' || c == L'"') { quote = c; i++; }
        else if (c == L'g') {
            macros[n++] = L'$'; macros[n++] = L'('; macros[n++] = L'g'; macros[n++] = L'g'; macros[n++] = L')';
            while (wide[i] == L'g') i++;
        } else if (wcschr(letters, c)) {
            for (run = 0; wide[i + run] == c; run++) ;
            macros[n++] = L'$'; macros[n++] = L'(';
            for (k = 0; k < run && n + 3 < EC_PICTURE_MAX; k++) macros[n++] = wide[i + k];
            macros[n++] = L')';
            i += run;
        } else macros[n++] = wide[i++];
    }
    macros[n] = 0;
    ec_utf8_clip(macros, out, cap);
}

bool ec_host_dt_format(int which, char *out, size_t cap) {
    static const LCTYPE types[] = { LOCALE_SSHORTDATE, LOCALE_SLONGDATE, LOCALE_SSHORTTIME, LOCALE_STIMEFORMAT };
    wchar_t wide[EC_PICTURE_MAX];
    int n;
    if (cap) out[0] = 0;
    if (!cap || which < 0 || which > 3) return false;
    n = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, types[which], wide, EC_PICTURE_MAX);
    if (n <= 1 || n > EC_PICTURE_MAX) return false;  /* nothing there, or longer than any format needs to be */
    ec_picture(wide, out, cap);
    return out[0] != 0;
}

/* ---------------------------------------------------------- file stamps ---- */

bool ec_host_file_stamp(const char *path, ec_host_stamp *stamp) {
    wchar_t *wide = ec_wide_path(path);
    WIN32_FILE_ATTRIBUTE_DATA info;
    bool ok = false;
    if (!wide) return false;
    if (GetFileAttributesExW(wide, GetFileExInfoStandard, &info) && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        stamp->written = ((unsigned long long)info.ftLastWriteTime.dwHighDateTime << 32) | info.ftLastWriteTime.dwLowDateTime;
        stamp->size = ((unsigned long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
        ok = true;
    }
    free(wide);
    return ok;
}

bool ec_host_stamp_time(ec_host_stamp stamp, int fields[6]) {
    FILETIME utc, local;
    SYSTEMTIME t;
    ULARGE_INTEGER value;
    value.QuadPart = stamp.written;
    utc.dwLowDateTime = value.LowPart;
    utc.dwHighDateTime = value.HighPart;
    if (!stamp.written || !FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &t)) return false;
    fields[0] = t.wYear;
    fields[1] = (int)t.wMonth;
    fields[2] = (int)t.wDay;
    fields[3] = (int)t.wHour;
    fields[4] = (int)t.wMinute;
    fields[5] = (int)t.wSecond;
    return true;
}

/* ------------------------------------------------------------- printing ---- */

/* what Printer Setup chose: the printer, its port and the way the paper lies */
static DEVMODEW *ec_setup_mode;
static wchar_t *ec_setup_device, *ec_setup_port;

/* the context of a printer: the one asked for, else what Printer Setup
 * chose, else the system's default one */
static HDC ec_printer_dc(const wchar_t *printer) {
    wchar_t *name = NULL;
    HDC dc = NULL;
    DWORD size = 0;
    if (printer) dc = CreateDCW(L"WINSPOOL", printer, NULL, NULL);
    else if (ec_setup_device) dc = CreateDCW(L"WINSPOOL", ec_setup_device, ec_setup_port, ec_setup_mode);
    else {
        GetDefaultPrinterW(NULL, &size);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && (name = (wchar_t *)malloc((size_t)size * sizeof *name)) != NULL) {
            if (GetDefaultPrinterW(name, &size)) dc = CreateDCW(L"WINSPOOL", name, NULL, NULL);
            free(name);
        }
    }
    return dc;
}

/* The font the pages are set in: the first face of the file, added for this
 * process alone (it is `added`, to be taken off again), else a fixed-pitch
 * font of the system's. The size is the one the screen gives the font. */
static HFONT ec_print_font(HDC dc, const char *font_file, int size, wchar_t **added) {
    LOGFONTW lf;
    HFONT font;
    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -MulDiv(size, GetDeviceCaps(dc, LOGPIXELSY), 96);
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    wcscpy(lf.lfFaceName, L"Courier New");
    if (font_file && *font_file) {
        FILE *fp = ec_host_open_read(font_file);
        ec_font_info info;
        if (fp) {
            if (ec_font_info_read_file(fp, 0, &info)) {
                wchar_t *family = ec_wide(info.family);
                if (family) {
                    wcsncpy(lf.lfFaceName, family, LF_FACESIZE - 1);
                    lf.lfFaceName[LF_FACESIZE - 1] = 0;
                    free(family);
                }
            }
            fclose(fp);
        }
        *added = ec_wide_path(font_file);
        if (!*added || AddFontResourceExW(*added, FR_PRIVATE, NULL) == 0) {   /* not a font the system can set: its own then */
            free(*added);
            *added = NULL;
            wcscpy(lf.lfFaceName, L"Courier New");
        }
    }
    font = CreateFontIndirectW(&lf);
    if (!font) {
        if (*added) RemoveFontResourceExW(*added, FR_PRIVATE, NULL);
        free(*added);
        *added = NULL;
    }
    return font;
}

static void ec_print_font_drop(HDC dc, HFONT font, HFONT previous, wchar_t *added) {
    if (previous) SelectObject(dc, previous);
    if (font) DeleteObject(font);
    if (added) {
        RemoveFontResourceExW(added, FR_PRIVATE, NULL);
        free(added);
    }
}

/* the paper and what the printer leaves free of it, in its pixels; on the
 * screen, where there is no printer: an A4 page */
static void ec_print_paper(HDC dc, ec_host_paper *out) {
    out->dpi = (float)GetDeviceCaps(dc, LOGPIXELSX);
    out->width = (float)GetDeviceCaps(dc, PHYSICALWIDTH);
    out->height = (float)GetDeviceCaps(dc, PHYSICALHEIGHT);
    out->left = (float)GetDeviceCaps(dc, PHYSICALOFFSETX);
    out->top = (float)GetDeviceCaps(dc, PHYSICALOFFSETY);
    out->right = out->width - (float)GetDeviceCaps(dc, HORZRES) - out->left;
    out->bottom = out->height - (float)GetDeviceCaps(dc, VERTRES) - out->top;
    if (out->width <= 0 || out->height <= 0) {
        int dpi = GetDeviceCaps(dc, LOGPIXELSX);
        out->width = (float)MulDiv(210, dpi, 254);
        out->height = (float)MulDiv(297, dpi, 254);
        out->left = out->top = out->right = out->bottom = 0;
    }
    if (out->right < 0) out->right = 0;
    if (out->bottom < 0) out->bottom = 0;
}

void ec_host_printers(ec_host_name_fn entry, void *user) {
    DWORD needed = 0, count = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 2, NULL, 0, &needed, &count);
    if (!needed) return;
    {
        BYTE *buffer = (BYTE *)malloc(needed);
        if (buffer && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 2, buffer, needed, &needed, &count)) {
            PRINTER_INFO_2W *info = (PRINTER_INFO_2W *)buffer;
            for (DWORD i = 0; i < count; i++) {
                char *name = ec_utf8(info[i].pPrinterName);
                bool go_on = name ? entry(name, (info[i].Attributes & PRINTER_ATTRIBUTE_DEFAULT) != 0, user) : true;
                free(name);
                if (!go_on) break;
            }
        }
        free(buffer);
    }
}

bool ec_host_paper_query(const char *printer, const char *font_file, int size, ec_host_paper *out) {
    wchar_t *wide = printer ? ec_wide_path(printer) : NULL;
    HDC dc = printer ? (wide ? ec_printer_dc(wide) : NULL) : ec_printer_dc(NULL);
    HFONT font, previous = NULL;
    wchar_t *added = NULL;
    SIZE m;
    TEXTMETRICW tm;
    bool ok = false;
    free(wide);
    if (!dc) dc = CreateICW(L"DISPLAY", NULL, NULL, NULL);   /* no such printer: the screen's paper */
    if (!dc) return false;
    memset(out, 0, sizeof *out);
    ec_print_paper(dc, out);
    font = ec_print_font(dc, font_file, size, &added);
    if (font) previous = (HFONT)SelectObject(dc, font);
    if (GetTextExtentPoint32W(dc, L"M", 1, &m) && GetTextMetricsW(dc, &tm)) {
        out->cell_w = (float)m.cx;
        out->line_h = (float)(tm.tmHeight + tm.tmExternalLeading);
        ok = out->cell_w > 0 && out->line_h > 0;
    }
    ec_print_font_drop(dc, font, previous, added);
    DeleteDC(dc);
    return ok;
}

typedef struct ec_print_job {
    HDC dc;
    HFONT font, previous;
    wchar_t *added;
    float cell_w;
    int copies;
    bool failed;
} ec_print_job;

void *ec_host_print_start(const ec_host_print_job *job, char *error, size_t cap) {
    ec_print_job *j = (ec_print_job *)calloc(1, sizeof *j);
    wchar_t *wide = job->printer ? ec_wide_path(job->printer) : NULL;
    wchar_t *title = ec_wide(job->title && *job->title ? job->title : "EditCraft");
    DOCINFOW info;
    SIZE m;
    if (error && cap) error[0] = 0;
    if (!j) {
        snprintf(error, cap, "Out of memory.");
        free(wide);
        free(title);
        return NULL;
    }
    j->dc = job->printer ? (wide ? ec_printer_dc(wide) : NULL) : ec_printer_dc(NULL);
    free(wide);
    if (!j->dc) {
        snprintf(error, cap, "The printer could not be opened.");
        free(j);
        free(title);
        return NULL;
    }
    j->copies = job->copies > 0 ? job->copies : 1;
    j->font = ec_print_font(j->dc, job->font_file, job->font_size, &j->added);
    if (j->font) j->previous = (HFONT)SelectObject(j->dc, j->font);
    SetBkMode(j->dc, TRANSPARENT);
    if (!GetTextExtentPoint32W(j->dc, L"M", 1, &m) || m.cx <= 0) m.cx = 1;
    j->cell_w = (float)m.cx;
    memset(&info, 0, sizeof info);
    info.cbSize = sizeof info;
    info.lpszDocName = title ? title : L"EditCraft";
    if (StartDocW(j->dc, &info) <= 0) {
        snprintf(error, cap, "The print job could not be started.");
        ec_print_font_drop(j->dc, j->font, j->previous, j->added);
        DeleteDC(j->dc);
        free(j);
        free(title);
        return NULL;
    }
    free(title);                                      /* the name was taken down when the job began */
    return j;
}

/* the rules between the text and its header and footer */
static void ec_print_rules(HDC dc, const ec_host_page *page) {
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(144, 144, 144)), previous;
    previous = (HPEN)SelectObject(dc, pen);
    if (page->header[0][0] || page->header[1][0] || page->header[2][0]) {
        MoveToEx(dc, (int)floorf(page->x0), (int)floorf(page->header_y + page->line_h) - 1, NULL);
        LineTo(dc, (int)floorf(page->x1), (int)floorf(page->header_y + page->line_h) - 1);
    }
    if (page->footer[0][0] || page->footer[1][0] || page->footer[2][0]) {
        MoveToEx(dc, (int)floorf(page->x0), (int)floorf(page->footer_y), NULL);
        LineTo(dc, (int)floorf(page->x1), (int)floorf(page->footer_y));
    }
    SelectObject(dc, previous);
    DeleteObject(pen);
}

/* a line of the header or of the footer: its parts from the left, the middle and the right */
static void ec_print_parts(HDC dc, const char *const part[3], float x0, float x1, float y) {
    for (int k = 0; k < 3; k++) {
        int len = part[k] ? (int)strlen(part[k]) : 0, units;
        wchar_t *wide;
        SIZE m;
        float x = x0;
        if (!len) continue;
        units = MultiByteToWideChar(CP_UTF8, 0, part[k], len, NULL, 0);
        if (units < 1) continue;
        wide = (wchar_t *)malloc((size_t)units * sizeof *wide);
        if (!wide) continue;
        MultiByteToWideChar(CP_UTF8, 0, part[k], len, wide, units);
        if (GetTextExtentPoint32W(dc, wide, units, &m)) {
            if (k == 1) x = x0 + ((x1 - x0) - (float)m.cx) * 0.5f;
            else if (k == 2) x = x1 - (float)m.cx;
            SetTextColor(dc, RGB(64, 64, 64));
            ExtTextOutW(dc, (int)floorf(x), (int)floorf(y), 0, NULL, wide, units, NULL);
        }
        free(wide);
    }
}

bool ec_host_page_print(void *handle, const ec_host_page *page) {
    ec_print_job *j = (ec_print_job *)handle;
    wchar_t *wide = NULL;
    int *dx = NULL;
    size_t cap = 0;
    bool ok = j != NULL;
    if (!ok) return false;
    for (int copy = 0; ok && copy < j->copies; copy++) {
        ok = StartPage(j->dc) > 0;
        if (ok && page) {
            if (page->separate_line) ec_print_rules(j->dc, page);
            ec_print_parts(j->dc, page->header, page->x0, page->x1, page->header_y);
            ec_print_parts(j->dc, page->footer, page->x0, page->x1, page->footer_y);
        }
        for (size_t i = 0; ok && page && i < page->count; i++) {
            const ec_host_print_text *t = &page->text[i];
            size_t n = 0, p = 0;
            while (ok && p < (size_t)t->len) {
                size_t next = ec_utf8_next(t->text, (size_t)t->len, p);
                int units = MultiByteToWideChar(CP_UTF8, 0, t->text + p, (int)(next - p), NULL, 0), u;
                if (units < 1) units = 1;
                if (n + (size_t)units + 2 > cap) {    /* room for this character, and for the next ones */
                    size_t bigger = cap ? cap * 2 : 64;
                    wchar_t *w = (wchar_t *)realloc(wide, bigger * sizeof *w);
                    int *d;
                    if (!w) { ok = false; break; }
                    wide = w;
                    d = (int *)realloc(dx, bigger * sizeof *d);
                    if (!d) { ok = false; break; }
                    dx = d;
                    cap = bigger;
                }
                MultiByteToWideChar(CP_UTF8, 0, t->text + p, (int)(next - p), wide + n, units);
                dx[n] = (int)(t->cells * j->cell_w + 0.5f);   /* a character is set as wide as its cells, whatever the font's own advance */
                for (u = 1; u < units; u++) dx[n + u] = 0;
                n += (size_t)units;
                p = next;
            }
            if (ok && n) {
                SetTextColor(j->dc, (COLORREF)t->color);
                ok = ExtTextOutW(j->dc, (int)floorf(t->x), (int)floorf(t->y), 0, NULL, wide, (int)n, dx) != 0;
            }
        }
        if (ok) ok = EndPage(j->dc) > 0;
    }
    free(wide);
    free(dx);
    if (!ok) j->failed = true;
    return ok;
}

void ec_host_print_end(void *handle, bool cancel) {
    ec_print_job *j = (ec_print_job *)handle;
    if (!j) return;
    if (cancel || j->failed) AbortDoc(j->dc);
    else EndDoc(j->dc);
    ec_print_font_drop(j->dc, j->font, j->previous, j->added);
    DeleteDC(j->dc);
    free(j);
}

static wchar_t *ec_wide_dup(const wchar_t *w) {
    size_t n = (wcslen(w) + 1) * sizeof *w;
    wchar_t *copy = (wchar_t *)malloc(n);
    if (copy) memcpy(copy, w, n);
    return copy;
}

bool ec_host_print_setup(void *window) {
    PRINTDLGW dialog;
    DEVMODEW *mode = NULL;
    wchar_t *device = NULL, *port = NULL;
    bool chosen;
    memset(&dialog, 0, sizeof dialog);
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = (HWND)window;
    dialog.Flags = PD_PRINTSETUP | PD_RETURNDC;
    chosen = PrintDlgW(&dialog) != 0;
    if (chosen && dialog.hDevMode) {
        DEVMODEW *source = (DEVMODEW *)GlobalLock(dialog.hDevMode);
        if (source) {
            mode = (DEVMODEW *)malloc(source->dmSize + source->dmDriverExtra);
            if (mode) memcpy(mode, source, source->dmSize + source->dmDriverExtra);
            GlobalUnlock(dialog.hDevMode);
        }
    }
    if (chosen && dialog.hDevNames) {
        DEVNAMES *names = (DEVNAMES *)GlobalLock(dialog.hDevNames);   /* its strings are wide for PrintDlgW */
        if (names) {
            device = ec_wide_dup((const wchar_t *)names + names->wDeviceOffset);
            port = ec_wide_dup((const wchar_t *)names + names->wOutputOffset);
            GlobalUnlock(dialog.hDevNames);
        }
    }
    if (dialog.hDevMode) GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames) GlobalFree(dialog.hDevNames);
    if (dialog.hDC) DeleteDC(dialog.hDC);
    if (chosen && mode && device && port) {           /* what was chosen is what the printers are asked for from now on */
        free(ec_setup_mode);
        free(ec_setup_device);
        free(ec_setup_port);
        ec_setup_mode = mode;
        ec_setup_device = device;
        ec_setup_port = port;
    } else {
        free(mode);
        free(device);
        free(port);
    }
    return chosen;
}

static const ec_host_printing ec_printing = { ec_host_printers, ec_host_paper_query, ec_host_print_start, ec_host_page_print, ec_host_print_end };

const ec_host_printing *ec_host_print_interface(void) { return &ec_printing; }
