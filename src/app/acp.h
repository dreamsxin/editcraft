/* Auto Completion and Suggest from Cliptext. Both are run from the frame's
 * input queue, never from the input hook. */
#ifndef EC_APP_ACP_H
#define EC_APP_ACP_H

#include <stdbool.h>
#include <stddef.h>

struct ec_app;
struct ec_document;

void ec_acp_init(struct ec_app *a);
void ec_acp_free(struct ec_app *a);
/* Lazy, per file type. filetype.c calls refresh whenever it drops the raw
 * resources, including changes to profiles and Refresh STX/ACP. */
bool ec_acp_load(int type);
void ec_acp_refresh(void);
/* True consumes Space. On false the caller types the ordinary space, also
 * when suppress is set (Shift/Win+Space) or Auto Completion is off. */
bool ec_acp_expand_space(struct ec_app *a, struct ec_document *d, bool suppress);
/* Shift+F2 opens the list. Only accepting a suggestion edits the document. */
bool ec_acp_suggest_cliptext(struct ec_app *a, struct ec_document *d);
/* Shared with suggest.c: replace [start, caret) without filling the first
 * hotspot with the abbreviation. */
bool ec_acp_apply(struct ec_app *a, struct ec_document *d, size_t start, const char *body);

#endif
