#ifndef EC_SEARCH_WEB_H
#define EC_SEARCH_WEB_H

#include <stdbool.h>
#include <stdint.h>

struct ec_app;
struct cui_ctx;

enum { EC_SEARCH_WEB_MAX = 512 };

typedef struct ec_search_web {
    unsigned generation;
    uint64_t serial;
    bool open, approved;
    /* Leave room for one more UTF-8 character so an oversized paste can be
     * flagged instead of offering to search a truncated prefix. */
    char query[EC_SEARCH_WEB_MAX + 4 + 1];
    char url[2048];
} ec_search_web;

bool ec_search_web_open(struct ec_app *a);
void ec_search_web_pending(struct ec_app *a);
void ec_search_web_dialog(struct cui_ctx *ui, struct ec_app *a);

#endif
