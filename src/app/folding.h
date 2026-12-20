/* folding.h: View > Code Folding. The blocks are those of the indentation of
 * the lines (core/ec_fold.c); a fold on a line collapses the block it begins,
 * and the views of the document pass over the lines it hides. */
#ifndef EC_APP_FOLDING_H
#define EC_APP_FOLDING_H

#include "core/ec_view.h"

struct ec_app;

typedef enum ec_fold_command {
    EC_FOLD_USE,                   /* View > Code Folding > Use Code Folding */
    EC_FOLD_COLLAPSE, EC_FOLD_EXPAND, EC_FOLD_TOGGLE,
    EC_FOLD_COLLAPSE_LEVEL, EC_FOLD_EXPAND_LEVEL, EC_FOLD_COLLAPSE_ALL, EC_FOLD_EXPAND_ALL
} ec_fold_command;

/* a command of View > Code Folding, on the document shown */
void ec_folding_run(struct ec_app *a, ec_fold_command what);
/* the fold box of `line` was taken with the pointer: the block under the line folds or unfolds. False when the line begins none */
bool ec_folding_toggle(struct ec_app *a, size_t line);

/* The caret of a view is never on a line that is hidden. Where one has come
 * under a fold (a search, Go to Line, an edit), the folds around it open; */
void ec_folding_reveal(ec_view *v);
/* where a command of folding has folded the block the caret is in, the caret
 * goes to the end of the line the fold sits on */
void ec_folding_settle(ec_view *v);

#endif
