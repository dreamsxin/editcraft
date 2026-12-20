#ifndef EC_WORKSPACE_H
#define EC_WORKSPACE_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stddef.h>

#define EC_PATH_MAX 1024
#define EC_LIST_ROW 24

struct ec_app;

typedef struct ec_location {
    char path[EC_PATH_MAX];
    int line, column;                    /* 1-based. A missing column means 1. */
} ec_location;

typedef struct ec_output_row {
    char *path, *text;
    int line, column;
    size_t byte_column;
    bool exact_byte;
} ec_output_row;

typedef struct ec_row_list {
    int selected, last_click;
    double click_time;
    cui_id owner;
    bool focus, scroll;
} ec_row_list;

typedef struct ec_output {
    ec_output_row *rows;
    int count, cap;
    ec_row_list list;
    bool show, reset_scroll;
    char summary[160];
} ec_output;

typedef struct ec_find_files {
    char what[512], folders[EC_PATH_MAX], masks[256], exclude[256];
    bool show, focus, recurse, case_sensitive, whole_word, regex, duplicates;
    bool pending;
    unsigned focus_generation;
    char error[128];
} ec_find_files;

const char *ec_path_name(const char *path);
char *ec_path_join(const char *folder, const char *name);
char *ec_path_parent(const char *path);   /* malloc'd, NULL at the root */
bool ec_name_matches(const char *name, const char *masks);
bool ec_go_to_file(struct ec_app *a, bool output_focused);
bool ec_output_parse(const char *text, ec_location *out);
bool ec_output_append(ec_output *out, const char *text);  /* raw tool text, with optional location */
void ec_output_clear(ec_output *out);
void ec_output_panel(cui_ctx *ui, struct ec_app *a);
void ec_find_files_panel(cui_ctx *ui, struct ec_app *a);
void ec_find_files_open(struct ec_app *a, const char *folder);
void ec_workspace_pending(struct ec_app *a);
void ec_workspace_init(struct ec_app *a);
void ec_row_list_reset(ec_row_list *list);
bool ec_row_list_has_input(cui_ctx *ui, const ec_row_list *list);
/* Submit one visible row. Returns true when activated. */
bool ec_row_list_item(cui_ctx *ui, ec_row_list *list, int index, const char *label, const char *detail);
void ec_row_list_scroll(cui_ctx *ui, ec_row_list *list, const char *id, float height);

#endif
