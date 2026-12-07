/* Tools > Set Directories. The platform/portable config root always holds
 * the directory choices, even when the program loads its settings elsewhere. */
#ifndef EC_DIRECTORIES_H
#define EC_DIRECTORIES_H

#include "app/workspace.h"          /* EC_PATH_MAX */

#include <stdbool.h>

typedef struct ec_directories {
    char base[EC_PATH_MAX];                  /* platform/portable root of directories.ini */
    char active_ini[EC_PATH_MAX], active_syntax[EC_PATH_MAX];
    char saved_ini[EC_PATH_MAX], saved_syntax[EC_PATH_MAX];   /* empty means use the default */
    char ini[EC_PATH_MAX], syntax[EC_PATH_MAX];             /* the dialog's draft overrides */
    const char *startup_error;               /* reason startup used a default */
    const char *error;                       /* validation/publish error in the dialog */
    unsigned generation;
    int action;                             /* work for the beginning of the next frame */
    bool open;
} ec_directories;

/* Load the overrides before reading any preferences or workspace. Accessors
 * return the startup choices (or NULL), which do not change while running. */
void ec_directories_init(ec_directories *d, const char *base);
const char *ec_directories_config(const ec_directories *d);
const char *ec_directories_syntax(const ec_directories *d);
const char *ec_directories_startup_error(const ec_directories *d);

/* Find a readable relative asset in Syntax/MyFiles and then Syntax. The
 * returned path is owned by the caller. */
char *ec_directories_find_asset(const char *syntax_dir, const char *name);

struct ec_app;
void ec_directories_open(struct ec_app *a);
void ec_directories_pending(struct ec_app *a);
void ec_directories_dialog(cui_ctx *ui, struct ec_app *a);

#endif
