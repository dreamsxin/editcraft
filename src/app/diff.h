/* Shared comparison snapshots for Compare Files and the read-only CLI. */
#ifndef EC_DIFF_H
#define EC_DIFF_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct ec_diff_rules {
    bool ignore_space, ignore_case, ignore_blank, ignore_eol;
    char pattern[256]; /* empty disables the per-line CUI regular expression */
} ec_diff_rules;

typedef struct ec_diff_line {
    size_t begin, end; /* original bytes including the line ending */
    int row;           /* zero-based viewer row, -1 when filtered out */
} ec_diff_line;

enum { EC_DIFF_ANCHORS = 32 };
typedef struct ec_diff_alignment {
    cui_diff_anchor pairs[EC_DIFF_ANCHORS];
    int count;
} ec_diff_alignment;

typedef struct ec_diff_data {
    ec_diff_alignment viewer; /* mapped anchors in the coordinates of text[] */
    char *text[2]; /* pass to cui_diff_view with the same rules.ignore_eol */
    cui_diff_hunk *hunks; /* zero-based lines of text[], not original lines */
    int count;
    cui_diff_stats stats;
    bool bare_cr;
    int ignored[2]; /* original lines absent from the viewer */
    int lines[2];
    ec_diff_line *map[2]; /* all original lines, including skipped lines */
    int *source[2];       /* viewer row -> index in map */
} ec_diff_data;

/* Callers strip the UTF-8 BOM and reject embedded NULs before building.
 * Inputs need not outlive the call. Use a fresh or freed out; failure leaves
 * it empty. NULL rules means exact comparison (standalone CR still maps to LF).
 * Regex removal precedes ASCII case folding and space/tab removal. Ignore
 * Blank skips empty and space/tab-only results. Ignore Case also applies to
 * the regex. Filtering is for inspection only: never merge filtered text. */
bool ec_diff_build(ec_diff_data *out, const char *left, const char *right,
                   const ec_diff_rules *rules, char *error, size_t cap);
/* Original zero-based line pairs. Reject rules that would hide an anchor. */
bool ec_diff_build_aligned(ec_diff_data *out, const char *left, const char *right, const ec_diff_rules *rules,
                           const ec_diff_alignment *alignment, char *error, size_t cap);
void ec_diff_free(ec_diff_data *data);
bool ec_diff_filtered(const ec_diff_rules *rules); /* excludes Ignore EOL */

/* Side 0 = left, 1 = right. [begin,end) covers the original lines and their
 * terminators, including skipped lines INSIDE the block but not adjacent ones.
 * A zero-line insertion is anchored before the next retained line or at EOF. */
void ec_diff_range(const ec_diff_data *data, int side, int start, int count, size_t *begin, size_t *end);

#endif
