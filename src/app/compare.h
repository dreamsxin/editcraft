/* File > Git/SVN > Compare Files: read-only snapshots of two open tabs. */
#ifndef EC_COMPARE_H
#define EC_COMPARE_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stdint.h>

struct ec_app;

typedef struct ec_compare {
    bool open, pending, bare_cr;
    unsigned generation;
    uint64_t serial[2], seq[2];
    char *text[2];
    const char *error;
    cui_diff_result result;
} ec_compare;

bool ec_compare_open(struct ec_app *a);
void ec_compare_pending(struct ec_app *a);
void ec_compare_dialog(cui_ctx *ui, struct ec_app *a);
void ec_compare_free(struct ec_app *a);

#endif
