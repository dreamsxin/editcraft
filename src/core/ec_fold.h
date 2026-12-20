/* ec_fold: code folding by the indentation of the lines, as View > Code
 * Folding of EditPlus does it. "This feature follows the code hierarchy based
 * on line indentation. The more leading spaces a line has, the further down it
 * is in the hierarchy."
 *
 * A line that is not blank begins a block when the next line that is not blank
 * is more indented than it is. The block runs up to the line before the next
 * one that is not blank and no more indented than the line that began it; the
 * blank lines in between belong to it. A fold (ec_doc_fold_*) on a line that
 * begins a block collapses it: the lines of the block are not shown.
 *
 * Which lines are shown is kept in an ec_fold_map for a view: the lines that
 * are, made again when the document, its folds or the tab width changes. The
 * functions take the map the view has (ec_fold_view), and nothing else of the
 * view. */
#ifndef EC_FOLD_H
#define EC_FOLD_H

#include "core/ec_doc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the indentation of a line in cells, tabs to the next stop of `tab`: 0 for a blank one */
int ec_fold_indent(const ec_doc *d, size_t line, int tab);
bool ec_fold_blank(const ec_doc *d, size_t line);
/* the line begins a block: the next line that is not blank is more indented */
bool ec_fold_point(const ec_doc *d, size_t line, int tab);
/* the last line of the block the line begins: the line itself when it begins none */
size_t ec_fold_end(const ec_doc *d, size_t line, int tab);

#define EC_FOLD_NONE SIZE_MAX
/* the innermost line whose block holds this one (of a blank line: of the line
 * before it that is not blank); EC_FOLD_NONE when there is none */
size_t ec_fold_parent(const ec_doc *d, size_t line, int tab);
/* opens every fold that hides `line`: the caret is never left on a line that is not shown */
void ec_fold_reveal(ec_doc *d, size_t line, int tab);

typedef struct ec_fold_map {
    size_t *shown;        /* the lines that are shown, ascending; NULL while every line is */
    size_t n, cap;
    uint64_t seq;         /* the document revision the map was made for */
    size_t folds;         /* and the state of the document's folds then */
    int tab;              /* set by the owner before the map is asked for */
    bool use;             /* View > Use Code Folding is on: the owner's to say */
    bool valid;
} ec_fold_map;

void ec_fold_map_free(ec_fold_map *m);
/* Makes the map one for the document as it is, when it is not already. False
 * when there was no room for it: every line is shown then. */
bool ec_fold_map_sync(ec_fold_map *m, const ec_doc *d);

/* Of a map that is current for `d` (ec_fold_view gives one): */
bool ec_fold_hidden(const ec_fold_map *m, const ec_doc *d, size_t line);
size_t ec_fold_next(const ec_fold_map *m, const ec_doc *d, size_t line);      /* the next line shown after `line`; the line count when none */
size_t ec_fold_prev(const ec_fold_map *m, const ec_doc *d, size_t line);      /* the last line shown before `line`; the line count when none */
size_t ec_fold_index(const ec_fold_map *m, const ec_doc *d, size_t line);     /* how many lines shown come before `line` */
size_t ec_fold_count(const ec_fold_map *m, const ec_doc *d);                  /* how many lines are shown */
size_t ec_fold_line_at(const ec_fold_map *m, const ec_doc *d, size_t index);  /* the line at a place among those shown; the line count when there is none */

struct ec_view;
/* the map of the view's document, with the view's tab width: made again there when it is out of date */
const ec_fold_map *ec_fold_view(const struct ec_view *v);

#ifdef __cplusplus
}
#endif
#endif
