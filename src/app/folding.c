/* folding.c: View > Code Folding, by the indentation of the lines. See the header. */
#include "app/app.h"
#include "app/folding.h"

#include <limits.h>
#include <stdio.h>

static int ec__tab(const ec_view *v) { return v->tab_size > 0 ? v->tab_size : 4; }

/* View > Use Code Folding: whether the folds of the documents hide lines */
static void ec__use(ec_app *a, bool on) {
    if (a->folding == on) return;
    a->folding = on;
    for (int i = 0; i < a->count; i++) {
        ec_view_folding(&a->docs[i].view, on);
        ec_view_folding(&a->docs[i].other, on);
    }
}

/* the views of the document after its folds changed: no caret under a fold, top lines that are shown, the caret in view */
static void ec__after(ec_document *d) {
    ec_folding_settle(&d->view);
    ec_folding_settle(&d->other);
    ec_view_top_shown(&d->view);
    ec_view_top_shown(&d->other);
    ec_view_ensure_visible(&d->view);
}

/* what became of the block under `line` */
static void ec__say(ec_app *a, const ec_doc *doc, size_t line, int tab, bool folded) {
    size_t hidden = ec_fold_end(doc, line, tab) - line;
    if (folded) ec_app_statusf(a, "Collapsed %lu line%s under line %lu.", (unsigned long)hidden, hidden == 1 ? "" : "s", (unsigned long)(line + 1));
    else ec_app_statusf(a, "Expanded the block under line %lu.", (unsigned long)(line + 1));
}

void ec_folding_reveal(ec_view *v) {
    size_t line = ec_view_caret_line(v);
    const ec_fold_map *folds = ec_fold_view(v);
    if (ec_fold_hidden(folds, v->doc, line)) ec_fold_reveal(v->doc, line, ec__tab(v));
}

void ec_folding_settle(ec_view *v) {
    size_t line = ec_view_caret_line(v), head;
    const ec_fold_map *folds = ec_fold_view(v);
    if (!ec_fold_hidden(folds, v->doc, line)) return;
    head = ec_fold_prev(folds, v->doc, line);     /* the fold sits on the line shown just before the block it hides */
    if (head >= ec_doc_line_count(v->doc)) return;
    ec_view_move(v, ec_doc_line_end(v->doc, head) - (size_t)ec_doc_line_term(v->doc, head), false);
}

bool ec_folding_toggle(ec_app *a, size_t line) {
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    int tab;
    bool folded;
    if (!d) return false;
    tab = ec__tab(&d->view);
    if (line >= ec_doc_line_count(&d->doc) || !ec_fold_point(&d->doc, line, tab)) return false;
    ec__use(a, true);
    folded = ec_doc_fold_toggle(&d->doc, line);
    ec__say(a, &d->doc, line, tab, folded);
    ec__after(d);
    return true;
}

/* the indentation of the next level: of the blocks not collapsed yet, the least
 * one (to collapse); of the blocks collapsed, the greatest one (to expand) */
static int ec__level(const ec_doc *doc, int tab, bool collapse) {
    size_t n = ec_doc_line_count(doc);
    int level = collapse ? INT_MAX : -1;
    for (size_t line = 0; line < n; line++) {
        int ind;
        if (!ec_fold_point(doc, line, tab)) continue;
        ind = ec_fold_indent(doc, line, tab);
        if (ec_doc_fold_has(doc, line) == collapse) continue;
        if (collapse ? ind < level : ind > level) level = ind;
    }
    return level;
}

void ec_folding_run(ec_app *a, ec_fold_command what) {
    ec_document *d = a->active >= 0 && a->active < a->count ? &a->docs[a->active] : NULL;
    ec_doc *doc;
    ec_view *v;
    size_t line, n, k, count = 0;
    int tab, level;
    if (!d) return;
    if (what == EC_FOLD_USE) {
        ec__use(a, !a->folding);
        for (int i = 0; i < a->count; i++) ec_folding_settle(&a->docs[i].view);   /* folds that were there all along may hide a caret now */
        ec_app_statusf(a, "Code folding: %s", a->folding ? "on" : "off");
        return;
    }
    ec__use(a, true);                              /* the commands of folding work with it on */
    doc = &d->doc;
    v = &d->view;
    tab = ec__tab(v);
    n = ec_doc_line_count(doc);
    line = ec_view_caret_line(v);
    switch (what) {
    case EC_FOLD_EXPAND:
        if (!ec_doc_fold_has(doc, line)) { ec_app_statusf(a, "Line %lu is not folded.", (unsigned long)(line + 1)); return; }
        ec_doc_fold_set(doc, line, false);
        ec__say(a, doc, line, tab, false);
        break;
    case EC_FOLD_COLLAPSE:
    case EC_FOLD_TOGGLE:
        if (what == EC_FOLD_TOGGLE && ec_doc_fold_has(doc, line)) {   /* folded: Toggle expands */
            ec_doc_fold_set(doc, line, false);
            ec__say(a, doc, line, tab, false);
            break;
        }
        if (!ec_fold_point(doc, line, tab)) line = ec_fold_parent(doc, line, tab);   /* the part of the code the caret is in */
        if (line == EC_FOLD_NONE || !ec_fold_point(doc, line, tab)) {
            ec_app_statusf(a, "There is no indented block here to collapse.");
            return;
        }
        if (!ec_doc_fold_set(doc, line, true)) { ec_app_statusf(a, "Out of memory."); return; }
        ec__say(a, doc, line, tab, true);
        break;
    case EC_FOLD_COLLAPSE_LEVEL:
    case EC_FOLD_EXPAND_LEVEL:
        level = ec__level(doc, tab, what == EC_FOLD_COLLAPSE_LEVEL);
        if (level == INT_MAX || level < 0) {
            ec_app_statusf(a, what == EC_FOLD_COLLAPSE_LEVEL ? "Every block is collapsed already." : "No block is collapsed.");
            return;
        }
        for (k = 0; k < n; k++)                        /* the whole code, one level: every block indented as that level is */
            if (ec_fold_point(doc, k, tab) && ec_fold_indent(doc, k, tab) == level && ec_doc_fold_set(doc, k, what == EC_FOLD_COLLAPSE_LEVEL)) count++;
        ec_app_statusf(a, what == EC_FOLD_COLLAPSE_LEVEL ? "Collapsed one level: %lu block%s." : "Expanded one level: %lu block%s.",
                       (unsigned long)count, count == 1 ? "" : "s");
        break;
    case EC_FOLD_COLLAPSE_ALL:
        for (k = 0; k < n; k++)
            if (ec_fold_point(doc, k, tab) && ec_doc_fold_set(doc, k, true)) count++;
        if (count) ec_app_statusf(a, "Collapsed all: %lu block%s.", (unsigned long)count, count == 1 ? "" : "s");
        else ec_app_statusf(a, "There is no indented block to collapse.");
        break;
    case EC_FOLD_EXPAND_ALL:
        count = ec_doc_fold_count(doc);
        ec_doc_folds_clear(doc);
        if (count) ec_app_statusf(a, "Expanded all: %lu block%s.", (unsigned long)count, count == 1 ? "" : "s");
        else ec_app_statusf(a, "No block is collapsed.");
        break;
    default:
        break;
    }
    ec__after(d);
}
