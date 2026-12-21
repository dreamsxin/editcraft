#ifndef EC_TIDY_H
#define EC_TIDY_H

#include <stdbool.h>

struct cui_ctx;
struct ec_app;

typedef struct ec_tidy {
    struct ec_tidy_job *job;  /* zero-initialized, at most one child per application */
} ec_tidy;

/* Edit > Utilities > HTML Tidy. True means the filter started. Poll after
 * the input queue at frame start, and stop any remaining child on exit. */
bool ec_tidy_command(struct ec_app *a, bool xml);
void ec_tidy_pending(struct cui_ctx *ui, struct ec_app *a);
void ec_tidy_free(struct ec_app *a);

#endif
