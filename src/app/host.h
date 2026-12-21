/* ec_host: what the platform gives the app. One file implements it for each
 * system (host_win32.c, host_posix.c); the app itself is the same everywhere. */
#ifndef EC_HOST_H
#define EC_HOST_H

#include <cui/cui.h>

#include "core/ec_datetime.h"

#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The services the core needs from the system: on Windows, the converter for
 * files that are in the system code page. Call before anything is opened. */
void ec_host_init(void);
/* EDITCRAFT_GIT or an executable in an absolute PATH entry. */
bool ec_host_git(char *out, size_t cap);

/* Where the settings and the session go (malloc'd; NULL when there is
 * nowhere). Windows: %APPDATA%\EditCraft. Elsewhere: $XDG_CONFIG_HOME/editcraft,
 * or ~/.config/editcraft. A directory called `config` next to the program is
 * used instead when there is one: that is the portable way to run. */
char *ec_host_config_dir(const char *program);

/* The directory the program runs from (malloc'd; "." when it cannot be
 * told): the syntax files that come with it are in its assets/syntax. */
char *ec_host_exe_dir(void);

/* The command line as UTF-8, whatever the system's code page is. On Windows
 * the program's own argv is in that code page, so the line is taken from the
 * system in wide form and what comes back is a new array; elsewhere the
 * program's argv is UTF-8 already and is handed back as it is. */
char **ec_host_args(int argc, char **argv);

/* Native UTF-8 paths. Directory callbacks see regular files and directories,
 * without following links. Names are valid only during the callback. False
 * from the callback stops the enumeration successfully. */
typedef bool (*ec_host_entry_fn)(const char *name, bool directory, void *user);
bool ec_host_list(const char *folder, ec_host_entry_fn entry, void *user);
char *ec_host_full_path(const char *path);       /* malloc'd, NULL on failure */

/* Local snapshot I/O: publish via an exclusive sibling temporary file.
 * The first publication fails rather than replacing an existing destination. */
bool ec_host_publish(const char *path, const char *temp, const char *data, size_t len, bool replace);
bool ec_host_make_dir(const char *path);
/* Files by their UTF-8 names. Renaming does not write over a file that is
 * there: it fails instead. */
bool ec_host_exists(const char *path);
bool ec_host_rename(const char *from, const char *to);
bool ec_host_remove(const char *path);
FILE *ec_host_open_read(const char *path);
FILE *ec_host_open_write(const char *path);          /* binary, truncate or create */
bool ec_host_replace(const char *from, const char *to); /* replace a file atomically within its filesystem */

/* A new directory accessible to the current user, and the system curl
 * executable. The caller owns the returned paths. */
char *ec_host_private_temp_dir(void);
bool ec_host_remove_dir(const char *path);
char *ec_host_system_curl(void);

/* A font for the scripts the built-in fonts do not cover, when the system has
 * one: the editor needs one to show Chinese, Japanese and Korean. It becomes
 * a fallback of the three built-in fonts, and comes back as the handle to add
 * to a font of the editor's own (View > Screen Font > Set Font); -1 when
 * there is none. */
int ec_host_font(cui_ctx *ui);

/* The font files of the system, each by its full UTF-8 path: TrueType,
 * OpenType and collection files. False from the callback stops. */
typedef bool (*ec_host_font_fn)(const char *path, void *user);
void ec_host_font_files(ec_host_font_fn entry, void *user);

/* The words a date and a time are written with, in the language of the
 * user's locale; `names` is cleared first. False when the system does not
 * say: the English names (ec_dt_names_english) stand in then. */
bool ec_host_dt_names(ec_dt_names *names);

/* The system's own format for `which` (0 the short date, 1 the long date, 2
 * the short time, 3 the long time), in the macros of ec_dt_expand. False when
 * the system does not say: `out` is empty then. */
bool ec_host_dt_format(int which, char *out, size_t cap);

/* What a file was when it was looked at: when it was last written and how
 * long it is, for telling whether it has changed since. */
typedef struct ec_host_stamp { unsigned long long written, size; } ec_host_stamp;

/* The file as it is now. False when it is not there, or is not a regular file. */
bool ec_host_file_stamp(const char *path, ec_host_stamp *stamp);

/* When the file of a stamp was last written, in the computer's own time: the
 * year as written, the month from 1, the day, the hour, the minute and the
 * second (a stamp of 0 says nothing). */
bool ec_host_stamp_time(ec_host_stamp stamp, int fields[6]);

/* View > Full Screen: the window fills the monitor it is on, without border or
 * title bar; switched off, it is back where and how it was. `window` is what
 * cui_app_native_window gives. Not every system has it: ask first. */
bool ec_host_can_full_screen(void);
void ec_host_full_screen(void *window, bool on);

/* ---- the window and its files (Window > Others, File > Others) ---- */

/* Window > Others > Always on Top: the window stays above the other
 * programs' windows. Not every system can be asked: ask first. `window` is
 * what cui_app_native_window gives. False when it could not be done. */
bool ec_host_can_stay_on_top(void);
bool ec_host_stay_on_top(void *window, bool on);

/* Window > Others > Minimize as Tray Icon. Call on the window's UI thread.
 * On: hide the window only after adding its icon. Clicking the icon or
 * switching off restores the window and releases the tray resources.
 * ec_host_tray(NULL, false) releases them at shutdown without restoring the
 * window. False on failure or where the notification area is unsupported. */
bool ec_host_can_tray(void);
bool ec_host_tray(void *window, bool on);

/* File > Others > Properties: ask the system to show the file's property
 * sheet. False if the request failed or the system has no such sheet. */
bool ec_host_file_properties(void *window, const char *path);

/* File > Others > Lock Files: NULL on failure or for non-regular files.
 * Windows permits shared reading and denies write and delete sharing.
 * POSIX uses a non-blocking exclusive advisory flock on the open file.
 * Other programs can still write, rename or unlink it without taking a
 * lock. The descriptor is closed on exec. Release before replacing the
 * file and lock the new file afterwards. ec_host_unlock accepts NULL. */
typedef struct ec_host_lock ec_host_lock;
ec_host_lock *ec_host_lock_file(const char *path);
void ec_host_unlock(ec_host_lock *lock);

/* Opens a URL or an e-mail address with the program the system keeps for it
 * (Search > Go to URL, Ctrl+double-click). False when that could not be
 * started. */
bool ec_host_open_url(const char *url);

/* View in Browser: the browser `program` is started with `argument` (the
 * document's address); a `program` that is NULL or empty asks for the system's
 * own browser, as ec_host_open_url does. False when it could not be started. */
bool ec_host_run_program(const char *program, const char *argument);

/* A disk drive that can be opened: its root directory ("C:\", "/"), and the
 * name the system gives it when it does ("" else). */
typedef struct ec_host_drive { char root[16]; char label[64]; } ec_host_drive;
#define EC_HOST_DRIVES_MAX 26
/* The drives, at most `cap` of them, in the order the system lists them
 * (View > Go to Drive List). Windows: the letters that have a medium in them.
 * Elsewhere: the root directory alone. What comes back is how many were written. */
size_t ec_host_drives(ec_host_drive *out, size_t cap);

/* ---- printing (print.c in the app lays the pages out) ---- */

/* What a printer puts on paper, in its own pixels: the paper, the margins it
 * leaves free itself, and the grid the text is set in. */
typedef struct ec_host_paper {
    float width, height;          /* the paper */
    float left, top, right, bottom;
    float cell_w, line_h;         /* a character cell, and a line of the font */
    float dpi;                    /* pixels to the inch, for margins given in millimetres */
} ec_host_paper;

/* The printers there are, by the names they are asked for below. False from
 * the callback stops. */
typedef bool (*ec_host_name_fn)(const char *name, bool is_default, void *user);
void ec_host_printers(ec_host_name_fn entry, void *user);

/* The paper and the grid of `printer` (NULL: the default one) with the first
 * face of `font_file` at `size` (the sizes the screen font is given in). A
 * `font_file` that is NULL, empty or not a font gives a fixed-pitch font of
 * the system's. Without a printer: an A4 page, 96 pixels to the inch. */
bool ec_host_paper_query(const char *printer, const char *font_file, int size, ec_host_paper *out);

/* A stretch of text on a page, in the printer's pixels from the top left
 * corner of the paper. Each character takes `cells` cells (1 or 2), whatever
 * the font's own advance: the page is a grid, as the editor is. */
typedef struct ec_host_print_text {
    const char *text;             /* UTF-8, `len` bytes, not ended by a NUL */
    int len, cells;
    float x, y;                   /* the left of the first cell; the top of the line */
    uint32_t color;               /* 0x00BBGGRR */
} ec_host_print_text;

typedef struct ec_host_page {
    const ec_host_print_text *text;
    size_t count;
    /* the header above the text and the footer below it: three parts each,
     * from the left, the middle and the right of the width x0 to x1; empty
     * strings when there is none. The lines are the top of theirs; `separate_line`
     * asks for a rule between the text and each of them. */
    const char *header[3], *footer[3];
    float x0, x1, header_y, footer_y;
    float line_h;                /* the height of a line: where the rule under the header goes */
    bool separate_line;
} ec_host_page;

typedef struct ec_host_print_job {
    const char *printer;          /* NULL: the default one */
    const char *title;            /* what the print queue shows */
    const char *font_file;        /* as above */
    int font_size;
    int copies;                   /* of each page, one after the other */
} ec_host_print_job;

/* A job is started, its pages come one at a time (each in the state the last
 * one left it: that is what shows how far it is, and lets it be stopped), and
 * it ends. The handle is NULL when the job could not be started, and `error`
 * says why then. */
void *ec_host_print_start(const ec_host_print_job *job, char *error, size_t cap);
bool ec_host_page_print(void *job, const ec_host_page *page);   /* false when the page failed */
void ec_host_print_end(void *job, bool cancel);

/* The system's own dialog for the printer, the paper and the way it lies
 * (Print page: Printer Setup). `window` is what cui_app_native_window gives;
 * it may be NULL. False when this system has no such dialog. What was chosen
 * there is what the printers are asked for from then on. */
bool ec_host_print_setup(void *window);

/* The five of these the app goes through, as one table: the program has the
 * system's own, and the self-test a stand-in that keeps what it was given. */
typedef struct ec_host_printing {
    void (*printers)(ec_host_name_fn entry, void *user);
    bool (*paper)(const char *printer, const char *font_file, int size, ec_host_paper *out);
    void *(*start)(const ec_host_print_job *job, char *error, size_t cap);
    bool (*page)(void *job, const ec_host_page *page);
    void (*end)(void *job, bool cancel);
} ec_host_printing;
const ec_host_printing *ec_host_print_interface(void);

#ifdef __cplusplus
}
#endif
#endif
