#ifndef EC_PREFERENCES_H
#define EC_PREFERENCES_H

#include "app/commands.h"
#include "app/filetype.h"
#include "app/templates.h"
#include "app/layout.h"
#include "app/colors.h"
#include "app/filechanges.h"
#include "app/spell_dict.h"
#include "app/toolbar.h"
#include <cui/cui.h>

#define EC_SHORTCUT_MAX 48

typedef struct ec_function_profile {
    char name[EC_FILE_TYPE_NAME_MAX];
    char pattern[EC_FUNCTION_PATTERN_MAX];
    bool partial;
} ec_function_profile;

/* The Tools page: what View in Browser shows the document with (browser.c) */
typedef struct ec_tools_prefs {
    char browser[4][EC_PATH_MAX];   /* Browser 1..4: the program that shows the document; empty: the system's own browser */
    char web_root[EC_PATH_MAX];     /* Web server root directory: a document in it is shown as an address on the server, not as a file */
    char web_host[128];             /* Web server IP or host name; empty: localhost */
    bool temp_file;                 /* Use temporary file in browser preview: a copy is shown, and the document is not saved */
} ec_tools_prefs;

/* The Print page: how documents are printed (print.c). */
#define EC_PRINT_TEXT_MAX 96        /* room for a header and for a footer */

typedef struct ec_print_prefs {
    int margin[4];               /* Left, Right, Top, Bottom, in millimetres */
    bool draw_margin;            /* Draw margin in preview */
    char header[EC_PRINT_TEXT_MAX], footer[EC_PRINT_TEXT_MAX];   /* their text, with the macros of the header and the footer */
    int first_page;              /* Beginning page number */
    bool separate_line;          /* Draw separating line */
    bool ignore_header;          /* Ignore header/footer */
    bool ignore_color;           /* Ignore text color */
    bool always_wrap;            /* Always apply word wrap */
    bool hide_numbers;           /* Hide line numbers */
    bool mirror;                 /* Fonts page: Printer font mirrors screen font */
} ec_print_prefs;

typedef struct ec_preferences {
    bool reload_files, reload_buffers, create_document;
    bool restore_place, smart_home;
    int recent_limit;
    ec_toolbar_config toolbar;
    int eol, encoding;
    double line_spacing;
    char shortcuts[EC_CMD_COUNT][EC_SHORTCUT_MAX];
    ec_function_profile function_profiles[EC_FILE_TYPE_MAX];
    size_t function_profile_count;
    ec_templates templates;
    ec_layout_prefs layout;
    ec_colors colors;
    ec_filechange_options file_changes;
    ec_tools_prefs tools;
    ec_print_prefs print;
    ec_spell_options spell;
} ec_preferences;

typedef struct ec_preferences_dialog {
    ec_preferences draft;
    ec_layout_draft layout;
    ec_colors_page colors_page;
    double font_size;
    bool open, pending;
    int page, command;
    int template_index, template_action;
    unsigned template_generation;
    char template_error[120];
    bool template_source_open;
    char filter[96], shortcut[EC_SHORTCUT_MAX], error[128];
    ec_type_profiles type_profiles;
    int type_origins[EC_FILE_TYPE_MAX];     /* live indexes when Preferences opened */
    ec_function_profile type_functions[EC_FILE_TYPE_MAX];
    bool type_function_set[EC_FILE_TYPE_MAX];
    int type_index, type_section, type_color;
    bool all_types, profile_dirty;
    /* Installed by the real Windows window. Headless tests may inject a fake. */
    bool (*associate_in_explorer)(const char *extensions, char *error, size_t cap);
    bool explorer_update_pending;
    char explorer_error[128];
    ec_custom_file_type custom_types[EC_FILE_TYPE_CUSTOM_MAX];
    size_t custom_count;
    int custom_selected;
    bool custom_dirty;
    char type_name[EC_FILE_TYPE_NAME_MAX], type_exts[EC_FILE_TYPE_EXTS_MAX];
    char type_stx[EC_FILE_TYPE_STX_MAX], type_host[EC_FILE_TYPE_STX_MAX];
    char type_comment[EC_FILE_TYPE_COMMENT_MAX], type_error[128];
    bool function_mode, function_default, function_partial;
    int function_type;
    unsigned function_edit_generation;
    char function_pattern[EC_FUNCTION_PATTERN_MAX], function_error[96];
    char margin[4][8], first_page[8];   /* the Print page's numbers, as its fields hold them */
    char print_error[96];
    unsigned print_generation;          /* counts the openings: the page's controls are new each time */
    bool reveal_page, collapsed[3];
    ec_toolbar_draft toolbar;
    int spell_browse;                 /* 1 or 2 while a language's Browse request is queued */
    unsigned spell_generation;
    char spell_alternate[2][512];     /* keep tags separate from paths while switching modes */
    char spell_error[128];
} ec_preferences_dialog;

struct ec_app;
void ec_preferences_open(struct ec_app *a);
void ec_preferences_open_type(struct ec_app *a, int type);
/* on the page Print Setup opens, as in EditPlus */
void ec_preferences_open_print(struct ec_app *a);
void ec_preferences_open_spell(struct ec_app *a);
void ec_preferences_open_templates(struct ec_app *a);
void ec_preferences_open_layout(struct ec_app *a);
void ec_preferences_panel(cui_ctx *ui, struct ec_app *a);
void ec_preferences_pending(struct ec_app *a);
const char *ec_shortcut_display(const struct ec_app *a, int command);
int ec_shortcut_lookup(const ec_preferences *p, int mods, int key);
bool ec_shortcut_set(ec_preferences *p, int command, const char *text, char *error, size_t cap);
const ec_function_profile *ec_function_profile_get(const ec_preferences *prefs, const char *name);
/* NULL pattern restores the built-in rule. An empty pattern disables scanning. */
bool ec_function_profile_set(ec_preferences *prefs, const char *name, const char *pattern, bool partial,
                             char *error, size_t cap);

#endif
