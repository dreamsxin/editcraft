/* ec_host for Windows: the system code page, the configuration directory,
 * the command line, and a font for the scripts the built-in fonts lack. */
#include "app/host.h"
#include "core/ec_doc.h"

#include <windows.h>
#include <shellapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
