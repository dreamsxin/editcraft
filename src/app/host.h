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

/* View > Full Screen: the window fills the monitor it is on, without border or
 * title bar; switched off, it is back where and how it was. `window` is what
 * cui_app_native_window gives. Not every system has it: ask first. */
bool ec_host_can_full_screen(void);
void ec_host_full_screen(void *window, bool on);

#ifdef __cplusplus
}
#endif
#endif
