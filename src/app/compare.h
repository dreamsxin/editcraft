/* Compare live text tabs. A merge is queued against the two snapshots;
 * only the target buffer changes, never its file on disk. */
#ifndef EC_COMPARE_H
#define EC_COMPARE_H

#include "app/diff.h"
#include "app/compare_sources.h"
#include "app/large_diff.h"
#include "app/compare_preview.h"
#include <cui/cui.h>
#include <stdbool.h>
#include <stdint.h>

struct ec_app;

enum { EC_COMPARE_BYTES = 1024 * 1024, EC_COMPARE_LINES = 10000 };

typedef enum ec_compare_mode {
    EC_COMPARE_NORMAL, EC_COMPARE_OFFER, EC_COMPARE_START, EC_COMPARE_RUNNING,
    EC_COMPARE_CANCEL, EC_COMPARE_STOPPED, EC_COMPARE_READY, EC_COMPARE_FAILED
} ec_compare_mode;

typedef struct ec_compare {
    bool open, pending;
    bool inline_view, show_all;
    bool rules_open, rules_pending;
    unsigned generation, field_generation;
    ec_diff_rules rules, draft;
    ec_diff_alignment alignment, proposed; /* indices in the original documents */
    bool align_open, align_pending;
    int selected_pair;
    char line[2][16], align_error[256];
    char rule_error[256], build_error[256];
    uint64_t marked, requested[2]; /* tab menu: stable identities, consumed at frame start */
    ec_compare_sources sources;
    uint64_t serial[2], seq[2];
    uint64_t undo_serial, undo_seq;
    int current, action;
    ec_compare_mode mode;
    ec_large_diff large;
    ec_compare_preview preview;
    ec_diff_data data;
    char *text[2]; /* borrowed from data for the viewer */
    const char *error, *notice;
    cui_diff_result result;
} ec_compare;

bool ec_compare_open(struct ec_app *a);
void ec_compare_pending(struct ec_app *a);
void ec_compare_dialog(cui_ctx *ui, struct ec_app *a);
void ec_compare_free(struct ec_app *a);

#endif
