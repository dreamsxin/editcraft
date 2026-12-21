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
#include <sys/file.h>
#include <sys/wait.h>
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

/* The window is the interface library's on this system (X11, Wayland, Cocoa):
 * staying on top, the notification area and the property sheet are not
 * reached from here. Lock Files is an advisory flock: it keeps out the
 * programs that ask about locks, not the others. */
bool ec_host_can_stay_on_top(void) { return false; }
bool ec_host_stay_on_top(void *window, bool on) { (void)window; (void)on; return false; }
bool ec_host_can_tray(void) { return false; }
bool ec_host_tray(void *window, bool on) { (void)window; (void)on; return false; }
bool ec_host_file_properties(void *window, const char *path) { (void)window; (void)path; return false; }

struct ec_host_lock { int fd; };

ec_host_lock *ec_host_lock_file(const char *path) {
    struct stat st;
    ec_host_lock *lock;
    int fd;
    /* Avoid opening devices. Check the actual descriptor too: a FIFO could
     * replace the file between stat and open, so even open must not wait. */
    if (!path || !*path || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return NULL;
    fd = open(path, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return NULL;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return NULL;
    }
    lock = malloc(sizeof *lock);
    if (!lock) { close(fd); return NULL; }
    lock->fd = fd;
    return lock;
}

void ec_host_unlock(ec_host_lock *lock) {
    if (!lock) return;
    flock(lock->fd, LOCK_UN);
    close(lock->fd);
    free(lock);
}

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

bool ec_host_stamp_time(ec_host_stamp stamp, int fields[6]) {
    time_t seconds;
    struct tm tm;
    if (!stamp.written) return false;
#if defined(__APPLE__) || defined(st_mtime)
    seconds = (time_t)(stamp.written / 1000000000ull);
#else
    seconds = (time_t)stamp.written;
#endif
    if (!localtime_r(&seconds, &tm)) return false;
    fields[0] = tm.tm_year + 1900;
    fields[1] = tm.tm_mon + 1;
    fields[2] = tm.tm_mday;
    fields[3] = tm.tm_hour;
    fields[4] = tm.tm_min;
    fields[5] = tm.tm_sec;
    return true;
}

/* ---------------------------------------------------------- web addresses ---- */

/* xdg-open (open on macOS) starts the program the system keeps for a URL; with
 * `program` that program is started with `argument` instead (View in Browser).
 * It goes its own way through a grandchild, so that there is no zombie to wait
 * for. Not compiled or run: there is no POSIX build where this was written. */
static bool ec_spawn(const char *program, const char *argument) {
    pid_t child;
    int status;
    if (!program || !*program || !argument || !*argument) return false;
    child = fork();
    if (child < 0) return false;
    if (child == 0) {
        pid_t runner = fork();
        if (runner == 0) {
            int null = open("/dev/null", O_WRONLY);   /* what it has to say is not the editor's */
            if (null >= 0) {
                dup2(null, STDOUT_FILENO);
                dup2(null, STDERR_FILENO);
                if (null > STDERR_FILENO) close(null);
            }
            execlp(program, program, argument, (char *)NULL);
            _exit(127);
        }
        _exit(runner < 0 ? 1 : 0);
    }
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

#if defined(__APPLE__)
#define EC_SYSTEM_OPENER "open"
#else
#define EC_SYSTEM_OPENER "xdg-open"
#endif

bool ec_host_open_url(const char *url) { return ec_spawn(EC_SYSTEM_OPENER, url); }

bool ec_host_run_program(const char *program, const char *argument) {
    return ec_spawn(program && *program ? program : EC_SYSTEM_OPENER, argument);
}

size_t ec_host_drives(ec_host_drive *out, size_t cap) {
    if (!cap) return 0;                             /* the one root there is: the system has no drive letters */
    memset(&out[0], 0, sizeof out[0]);
    snprintf(out[0].root, sizeof out[0].root, "/");
    return 1;
}

/* ------------------------------------------------------------- printing ---- */
/* Not there on these systems yet: the pages are laid out for an A4 sheet at
 * 96 pixels to the inch (that is what the preview shows), and no job can be
 * started. */

void ec_host_printers(ec_host_name_fn entry, void *user) { (void)entry; (void)user; }

bool ec_host_paper_query(const char *printer, const char *font_file, int size, ec_host_paper *out) {
    (void)printer;
    (void)font_file;
    (void)size;
    memset(out, 0, sizeof *out);
    out->width = 794;                                /* A4: 210 by 297 millimetres */
    out->height = 1123;
    out->dpi = 96;
    out->cell_w = 7;                                 /* a fixed-pitch font of about 10 points */
    out->line_h = 14;
    return true;
}

void *ec_host_print_start(const ec_host_print_job *job, char *error, size_t cap) {
    (void)job;
    snprintf(error, cap, "Printing is not available on this system yet.");
    return NULL;
}

bool ec_host_page_print(void *job, const ec_host_page *page) { (void)job; (void)page; return false; }
void ec_host_print_end(void *job, bool cancel) { (void)job; (void)cancel; }
bool ec_host_print_setup(void *window) { (void)window; return false; }

static const ec_host_printing ec_printing = { ec_host_printers, ec_host_paper_query, ec_host_print_start, ec_host_page_print, ec_host_print_end };

const ec_host_printing *ec_host_print_interface(void) { return &ec_printing; }
