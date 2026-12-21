/* Compare live text tabs. A merge is queued against the two snapshots;
 * only the target buffer changes, never its file on disk. */
#ifndef EC_COMPARE_H
#define EC_COMPARE_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stdint.h>

struct ec_app;

typedef struct ec_compare {
    bool open, pending, bare_cr;
    bool inline_view, show_all, ignore_eol;
    unsigned generation;
    uint64_t serial[2], seq[2];
    uint64_t undo_serial, undo_seq;
    int current, action;
    char *text[2];
    const char *error, *notice;
    cui_diff_result result;
} ec_compare;

bool ec_compare_open(struct ec_app *a);
void ec_compare_pending(struct ec_app *a);
void ec_compare_dialog(cui_ctx *ui, struct ec_app *a);
void ec_compare_free(struct ec_app *a);

#endif
