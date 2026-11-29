#ifndef EC_PREFERENCES_H
#define EC_PREFERENCES_H

#include "app/commands.h"
#include "app/filetype.h"
#include <cui/cui.h>

#define EC_SHORTCUT_MAX 48

typedef struct ec_preferences {
    bool reload_files, reload_buffers, create_document;
    int eol, encoding;
    double line_spacing;
    char shortcuts[EC_CMD_COUNT][EC_SHORTCUT_MAX];
} ec_preferences;

typedef struct ec_preferences_dialog {
    ec_preferences draft;
    double font_size;
    bool open, pending;
    int page, command;
    char filter[96], shortcut[EC_SHORTCUT_MAX], error[128];
    ec_custom_file_type custom_types[EC_FILE_TYPE_CUSTOM_MAX];
    size_t custom_count;
    int custom_selected;
    bool custom_dirty;
    char type_name[EC_FILE_TYPE_NAME_MAX], type_exts[EC_FILE_TYPE_EXTS_MAX];
    char type_stx[EC_FILE_TYPE_STX_MAX], type_host[EC_FILE_TYPE_STX_MAX];
    char type_comment[EC_FILE_TYPE_COMMENT_MAX], type_error[128];
} ec_preferences_dialog;

struct ec_app;
void ec_preferences_open(struct ec_app *a);
void ec_preferences_panel(cui_ctx *ui, struct ec_app *a);
void ec_preferences_pending(struct ec_app *a);
const char *ec_shortcut_display(const struct ec_app *a, int command);
int ec_shortcut_lookup(const ec_preferences *p, int mods, int key);
bool ec_shortcut_set(ec_preferences *p, int command, const char *text, char *error, size_t cap);

#endif
