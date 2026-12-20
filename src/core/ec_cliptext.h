#ifndef EC_CLIPTEXT_H
#define EC_CLIPTEXT_H

#include "core/ec_view.h"

typedef struct ec_clip_entry { char *name, *body; } ec_clip_entry;
typedef struct ec_clip_library {
    char *title;
    ec_clip_entry *entries;
    size_t count;
} ec_clip_library;

/* On success replace the library. On failure retain the old contents. */
bool ec_clip_library_parse(ec_clip_library *library, const char *text, size_t len);
void ec_clip_library_free(ec_clip_library *library);
bool ec_view_insert_clip(ec_view *view, const char *body, const char *date);
/* Replace a typed abbreviation without wrapping it into the first hotspot.
 * Quick Insert positions the caret in the first () when no hotspot is given. */
bool ec_view_complete_clip(ec_view *v, size_t start, size_t end, const char *body, const char *date, bool quick);
/* True when a multiple-hotspot session consumed the navigation or cancel. */
bool ec_view_clip_step(ec_view *view, bool backwards);
bool ec_view_clip_cancel(ec_view *view); /* also frees state before replacing or freeing the view */

#endif
