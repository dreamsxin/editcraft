/* Batch changes to open documents (docopts.c). */
#ifndef EC_MULTI_H
#define EC_MULTI_H

#include <stdbool.h>
#include <stdint.h>

struct ec_app;
typedef struct cui_ctx cui_ctx;

enum { EC_MULTI_MAX = 256 };

typedef struct ec_multi {
    bool open, pending;
    int cmd, count, choice;          /* choice: ec_eol or the index in ec_file_types */
    uint64_t serial[EC_MULTI_MAX];   /* rows keep their documents across tab moves */
    bool checked[EC_MULTI_MAX];
} ec_multi;

void ec_multi_open(struct ec_app *a, int cmd);
void ec_multi_pending(struct ec_app *a);
void ec_multi_dialog(cui_ctx *ui, struct ec_app *a);

#endif
