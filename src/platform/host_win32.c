/* ec_host for Windows: the system code page, the configuration directory,
 * the command line, and a font for the scripts the built-in fonts lack. */
#include "app/host.h"
#include "core/ec_doc.h"

#include <windows.h>
#include <shellapi.h>

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

bool ec_host_make_dir(const char *path) {
    wchar_t *wide = ec_wide_path(path);
    bool ok = wide && (CreateDirectoryW(wide, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    DWORD attr = wide ? GetFileAttributesW(wide) : INVALID_FILE_ATTRIBUTES;
    free(wide);
    return ok && attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool ec_host_publish(const char *path, const char *temp, const char *data, size_t len, bool replace) {
    wchar_t *dest = ec_wide_path(path), *stage = ec_wide_path(temp);
    FILE *out = dest && stage ? _wfopen(stage, L"wbx") : NULL;
    bool ok = false;
    if (out) {
        ok = fwrite(data, 1, len, out) == len;
        if (fclose(out) != 0) ok = false;
        if (ok) ok = MoveFileExW(stage, dest, replace ? MOVEFILE_REPLACE_EXISTING : 0) != 0;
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
    bool ok = a && b && MoveFileExW(a, b, 0) != 0;   /* without MOVEFILE_REPLACE_EXISTING: a file that is there stays */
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
    wchar_t *wide = ec_wide_path(path);
    DWORD n = wide ? GetFullPathNameW(wide, 0, NULL, NULL) : 0;
    wchar_t *full = n ? malloc((size_t)n * sizeof *full) : NULL;
    DWORD used = full ? GetFullPathNameW(wide, n, full, NULL) : 0;
    char *result = used && used < n ? ec_utf8_path(full) : NULL;
    free(full);
    free(wide);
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

void ec_host_font(cui_ctx *ui) {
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
        return;
    }
}
