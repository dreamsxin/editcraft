/* ec_host for macOS, Linux and the BSDs. The system has no single code page
 * to fall back on: files that are not UTF-8 or UTF-16 are refused, as the
 * program has no converter for them here. The command line is UTF-8 already
 * wherever the locale says so. */
#include "app/host.h"
#include "core/ec_doc.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

char *ec_host_private_temp_dir(void) {
    const char *parent = getenv("TMPDIR");
    if (!parent || *parent != '/') parent = "/tmp";
    size_t n = strlen(parent) + sizeof "/editcraft-XXXXXX";
    char *path = malloc(n);
    if (!path) return NULL;
    snprintf(path, n, "%s/editcraft-XXXXXX", parent);
    if (mkdtemp(path)) return path;
    free(path);
    return NULL;
}

bool ec_host_remove_dir(const char *path) { return rmdir(path) == 0; }

char *ec_host_system_curl(void) {
    static const char *const paths[] = { "/usr/bin/curl", "/bin/curl", "/usr/local/bin/curl" };
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        struct stat st;
        if (stat(paths[i], &st) == 0 && S_ISREG(st.st_mode) && access(paths[i], X_OK) == 0) return strdup(paths[i]);
    }
    return NULL;
}

bool ec_host_make_dir(const char *path) {
    struct stat st;
    if (mkdir(path, 0700) == 0 || errno == EEXIST) return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
    return false;
}

bool ec_host_publish(const char *path, const char *temp, const char *data, size_t len, bool replace) {
    int fd = open(temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
    FILE *out;
    bool ok;
    if (fd < 0) return false;
    out = fdopen(fd, "wb");
    if (!out) { close(fd); unlink(temp); return false; }
    ok = fwrite(data, 1, len, out) == len;
    if (fclose(out) != 0) ok = false;
    if (ok) ok = (replace ? rename(temp, path) : link(temp, path)) == 0;
    if (!ok || !replace) unlink(temp);
    return ok;
}

FILE *ec_host_open_read(const char *path) { return fopen(path, "rb"); }
FILE *ec_host_open_write(const char *path) { return fopen(path, "wb"); }
bool ec_host_replace(const char *from, const char *to) { return rename(from, to) == 0; }

/* Full screen is not there on this system yet: the window belongs to the
 * interface library's X11 or Wayland backend. */
bool ec_host_can_full_screen(void) { return false; }
void ec_host_full_screen(void *window, bool on) { (void)window; (void)on; }

bool ec_host_exists(const char *path) { return access(path, F_OK) == 0; }
bool ec_host_rename(const char *from, const char *to) {
    struct stat st;
    if (stat(to, &st) == 0) return false;             /* a file that is there stays */
    return rename(from, to) == 0;
}
bool ec_host_remove(const char *path) { return unlink(path) == 0; }

char *ec_host_full_path(const char *path) {
    return realpath(path, NULL);
}

bool ec_host_list(const char *folder, ec_host_entry_fn entry, void *user) {
    DIR *dir = opendir(folder);
    bool ok = true;
    if (!dir) return false;
    for (;;) {
        struct dirent *item;
        struct stat st;
        errno = 0;
        item = readdir(dir);
        if (!item) { ok = errno == 0; break; }
        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0 ||
            fstatat(dirfd(dir), item->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if ((S_ISDIR(st.st_mode) || S_ISREG(st.st_mode)) &&
            !entry(item->d_name, S_ISDIR(st.st_mode), user)) break;
    }
    closedir(dir);
    return ok;
}

void ec_host_init(void) {
    ec_io_set_system_codec(NULL, NULL);
}

char *ec_host_config_dir(const char *program) {
    const char *base = getenv("XDG_CONFIG_HOME");
    const char *home;
    char path[1024];
    if (program) {                           /* a `config` directory next to the program: the portable way */
        size_t n = strlen(program);
        struct stat st;
        while (n && program[n - 1] != '/') n--;
        if (n && n + 7 <= sizeof path) {
            memcpy(path, program, n);
            memcpy(path + n, "config", 7);
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return strdup(path);
        }
    }
    if (base && *base) snprintf(path, sizeof path, "%s/editcraft", base);
    else {
        home = getenv("HOME");
        if (!home || !*home) return NULL;
        snprintf(path, sizeof path, "%s/.config/editcraft", home);
    }
    mkdir(path, 0700);                       /* it may be there already */
    return strdup(path);
}

char *ec_host_exe_dir(void) {
    char path[1024], *slash;
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return strdup(".");
    path[n] = '\0';
    slash = strrchr(path, '/');
    if (slash) *slash = '\0';
    return strdup(path);
}

char **ec_host_args(int argc, char **argv) {
    (void)argc;
    return argv;
}

int ec_host_font(cui_ctx *ui) {
    static const char *const fonts[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/truetype/droid/DroidSansFallback.ttf",
    };
    for (size_t i = 0; i < sizeof fonts / sizeof fonts[0]; i++) {
        FILE *f = fopen(fonts[i], "rb");
        cui_font font;
        if (!f) continue;
        fclose(f);
        font = cui_font_load_file(ui, fonts[i]);
        if (font < 0) continue;
        cui_font_add_fallback(ui, CUI_FONT_MONO, font);
        cui_font_add_fallback(ui, CUI_FONT_BODY, font);
        cui_font_add_fallback(ui, CUI_FONT_MEDIUM, font);
        return font;
    }
    return -1;
}

/* --------------------------------------------- the font files ---- */
/* The usual places, those of the user first, and what they hold below the
 * first level (macOS sorts its fonts into folders). Nothing registers fonts
 * system-wide here as Windows does, so a file that is somewhere else is not
 * seen; nor are links, like everywhere the folders are read. */

typedef struct {
    ec_host_font_fn entry;
    void *user;
    const char *folder;
    int depth;
} ec_font_sink;

static char *ec_font_path(const char *folder, const char *name) {
    size_t f = strlen(folder), n = strlen(name);
    char *path = (char *)malloc(f + n + 2);
    if (!path) return NULL;
    memcpy(path, folder, f);
    path[f] = '/';
    memcpy(path + f + 1, name, n + 1);
    return path;
}

static bool ec_font_visit(const char *name, bool directory, void *user) {
    ec_font_sink *sink = (ec_font_sink *)user;
    size_t n = strlen(name);
    char *path = ec_font_path(sink->folder, name);
    bool more = true;
    if (!path) return false;
    if (directory) {
        if (sink->depth < 8) {
            const char *outer = sink->folder;
            sink->folder = path;
            sink->depth++;
            ec_host_list(path, ec_font_visit, sink);
            sink->depth--;
            sink->folder = outer;
        }
    } else if (n > 4 && (strcasecmp(name + n - 4, ".ttf") == 0 || strcasecmp(name + n - 4, ".otf") == 0 ||
                         strcasecmp(name + n - 4, ".ttc") == 0 || strcasecmp(name + n - 4, ".otc") == 0)) {
        more = sink->entry(path, sink->user);
    }
    free(path);
    return more;
}

static void ec_font_under(const char *folder, const char *leaf, ec_font_sink *sink) {
    char *path = ec_font_path(folder, leaf);
    if (!path) return;
    sink->folder = path;
    sink->depth = 0;
    ec_host_list(path, ec_font_visit, sink);
    free(path);
}

void ec_host_font_files(ec_host_font_fn entry, void *user) {
    static const char *const folders[] = {
        "/System/Library/Fonts", "/Library/Fonts",          /* macOS */
        "/usr/share/fonts", "/usr/local/share/fonts",        /* Linux and the BSDs */
        "/usr/X11R6/lib/X11/fonts",
    };
    ec_font_sink sink = { entry, user, NULL, 0 };
    const char *home = getenv("HOME"), *data = getenv("XDG_DATA_HOME");
    if (data && *data) ec_font_under(data, "fonts", &sink);
    if (home && *home) {
        ec_font_under(home, ".local/share/fonts", &sink);
        ec_font_under(home, ".fonts", &sink);
        ec_font_under(home, "Library/Fonts", &sink);        /* macOS */
    }
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; i++) {
        sink.folder = folders[i];
        sink.depth = 0;
        ec_host_list(folders[i], ec_font_visit, &sink);
    }
}

/* ------------------------------------------------ dates and times ---- */
/* The system is not asked for the words of its language or for its own date
 * and time formats: the English names and the program's four formats stand
 * in. Not compiled or run: there is no POSIX build where this was written. */

bool ec_host_dt_names(ec_dt_names *names) {
    memset(names, 0, sizeof *names);
    return false;
}

bool ec_host_dt_format(int which, char *out, size_t cap) {
    (void)which;
    if (cap) out[0] = 0;
    return false;
}

bool ec_host_file_stamp(const char *path, ec_host_stamp *stamp) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
#if defined(__APPLE__)
    stamp->written = (unsigned long long)st.st_mtimespec.tv_sec * 1000000000ull + (unsigned long long)st.st_mtimespec.tv_nsec;
#elif defined(st_mtime)                 /* glibc and the BSDs: the nanoseconds are in st_mtim */
    stamp->written = (unsigned long long)st.st_mtim.tv_sec * 1000000000ull + (unsigned long long)st.st_mtim.tv_nsec;
#else
    stamp->written = (unsigned long long)st.st_mtime;
#endif
    stamp->size = (unsigned long long)st.st_size;
    return true;
}
