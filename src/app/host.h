/* ec_host: what the platform gives the app. One file implements it for each
 * system (host_win32.c, host_posix.c); the app itself is the same everywhere. */
#ifndef EC_HOST_H
#define EC_HOST_H

#include <cui/cui.h>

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

/* A font for the scripts the built-in fonts do not cover, when the system has
 * one: the editor needs one to show Chinese, Japanese and Korean. */
void ec_host_font(cui_ctx *ui);

/* View > Full Screen: the window fills the monitor it is on, without border or
 * title bar; switched off, it is back where and how it was. `window` is what
 * cui_app_native_window gives. Not every system has it: ask first. */
bool ec_host_can_full_screen(void);
void ec_host_full_screen(void *window, bool on);

#ifdef __cplusplus
}
#endif
#endif
