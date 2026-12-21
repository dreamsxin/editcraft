/* Read-only comparison of two live documents. The caller checks edit_seq
 * and supplies the same unchanged texts on each step, even if tabs move. */
#ifndef EC_LARGE_DIFF_H
#define EC_LARGE_DIFF_H

#include "app/diff.h"
#include "core/ec_doc.h"

enum { EC_LARGE_BYTES = 16 * 1024 * 1024, EC_LARGE_LINES = 250000 };

typedef struct ec_large_diff {
    ec_diff_data data;
    float progress;
    bool done;
    const char *error;

    /* Private. Only the result array and a fixed lookahead window are owned. */
    struct ec_large_state *state;
} ec_large_diff;

/* Start with a zeroed or freed job. A failure sets both done and error.
 * On success use data.lines, hunks and stats only (no snapshots or maps).
 * Free after completion or to cancel between any two steps. */
void ec_large_start(ec_large_diff *job, const ec_doc *left, const ec_doc *right, bool ignore_eol);
void ec_large_step(ec_large_diff *job, const ec_doc *left, const ec_doc *right);
void ec_large_free(ec_large_diff *job);

#endif
