#ifndef EC_INSPECT_H
#define EC_INSPECT_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stddef.h>

struct ec_app;

typedef struct ec_inspector {
    char *path, *temp, *last, *pending;
    size_t last_size, pending_size;
    bool text, failed;
    cui_rect ime_anchor;
    bool has_ime_anchor;
} ec_inspector;

/* Explicitly enabled for this instance only. The destination must not exist. */
bool ec_inspect_start(ec_inspector *inspect, const char *path, bool text);
/* Stage before layout and flush after the frame is presented. */
void ec_inspect_stage(cui_ctx *ui, struct ec_app *a);
void ec_inspect_flush(struct ec_app *a);
void ec_inspect_free(ec_inspector *inspect);

#endif
