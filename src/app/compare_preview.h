#ifndef EC_COMPARE_PREVIEW_H
#define EC_COMPARE_PREVIEW_H

#include "app/diff.h"
#include "core/ec_doc.h"

/* Zero on a new comparison result. Changing the selected hunk resets the
 * position automatically. No document, diff or frame storage is retained. */
typedef struct ec_compare_preview {
    int first;              /* first row within the block plus context */
    size_t offset;          /* shared byte offset within long lines */
    int selection;          /* one-based hunk, zero for an equal pair */
    size_t matched;         /* shared prefix checked so far */
    bool located;
} ec_compare_preview;

void ec_compare_preview_draw(cui_ctx *ui, ec_compare_preview *state, const ec_doc *left, const ec_doc *right,
                             const ec_diff_data *data, int *current, float height);

#endif
