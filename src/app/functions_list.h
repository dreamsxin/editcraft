#ifndef EC_FUNCTIONS_LIST_H
#define EC_FUNCTIONS_LIST_H

#include "app/workspace.h"
#include "core/ec_search.h"

#include "app/filetype.h"

typedef struct ec_function_row {
    size_t line;
    char *text;
} ec_function_row;

typedef struct ec_functions {
    ec_function_row *rows;
    int *visible;
    int count, capacity, visible_count, activate;
    ec_row_list list;
    uint64_t document, revision;
    size_t scan_line, scan_end;
    ec_matcher matcher;
    char indexed_pattern[EC_FUNCTION_PATTERN_MAX];
    char filter[128];
    bool indexed_partial, retain_filter, focus_filter, limited;

    bool dialog_open, dialog_pending, draft_partial;
    uint64_t draft_document;
    unsigned dialog_generation;
    char draft_pattern[EC_FUNCTION_PATTERN_MAX], error[96];
} ec_functions;

struct ec_app;
const char *ec_function_builtin_pattern(int file_type);
void ec_functions_init(ec_functions *f);
void ec_functions_free(ec_functions *f);
void ec_functions_command(struct ec_app *a, int command);
void ec_functions_focus(struct ec_app *a);
void ec_functions_key(struct ec_app *a, int key);
void ec_functions_pending(struct ec_app *a);
void ec_functions_panel(cui_ctx *ui, struct ec_app *a);
void ec_functions_dialog(cui_ctx *ui, struct ec_app *a);

#endif
