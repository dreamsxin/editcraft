/* File sources for Compare Files. Only explicitly opened tabs are editable. */
#ifndef EC_COMPARE_SOURCES_H
#define EC_COMPARE_SOURCES_H

#include "app/workspace.h"
#include <cui/cui.h>
#include <stdint.h>

struct ec_app;
struct ec_compare;
struct ec_document;

typedef struct ec_compare_choice {
    uint64_t serial; /* zero for a path */
    char path[EC_PATH_MAX];
} ec_compare_choice;

typedef struct ec_compare_sources {
    struct ec_document *disk[2]; /* owned, read-only snapshots, no editor views */
    ec_compare_choice draft[2];
    bool choosing, apply, reload;
    int browse, edit; /* 1 = left, 2 = right */
    unsigned generation;
    char error[256];
} ec_compare_sources;

struct ec_document *ec_compare_tab(struct ec_app *a, uint64_t serial);
struct ec_document *ec_compare_side(struct ec_app *a, int side);
void ec_compare_sources_free(struct ec_compare *c);
void ec_compare_choose(struct ec_compare *c);
void ec_compare_drop(cui_ctx *ui, struct ec_app *a);
bool ec_compare_sources_pending(struct ec_app *a);
void ec_compare_choose_page(cui_ctx *ui, struct ec_app *a);
bool ec_compare_header(cui_ctx *ui, struct ec_app *a);

#endif
