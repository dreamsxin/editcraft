/* The HTML Toolbar follows the active document's file type. Zero initialization
 * gives the defaults. A click remembers its target until the next frame. */
#ifndef EC_HTML_TOOLBAR_H
#define EC_HTML_TOOLBAR_H

#include "app/filetype.h"
#include <cui/cui.h>
#include <stdbool.h>
#include <stdint.h>

struct ec_app;
struct ec_html_tool;

typedef struct ec_html_toolbar {
    bool flipped[EC_FILE_TYPE_BUILTIN_MAX];
    char custom[EC_FILE_TYPE_CUSTOM_MAX][EC_FILE_TYPE_NAME_MAX];
    const struct ec_html_tool *pending;
    const char *body;                 /* static Cliptext template */
    uint64_t serial, seq;
    size_t anchor, caret;
    bool lower_pane, direct_image;
} ec_html_toolbar;

bool ec_html_toolbar_visible(const struct ec_app *a);
void ec_html_toolbar_toggle(struct ec_app *a);
void ec_html_toolbar_draw(cui_ctx *ui, struct ec_app *a);
void ec_html_toolbar_pending(struct ec_app *a);

#endif
