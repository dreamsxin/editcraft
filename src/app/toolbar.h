#ifndef EC_TOOLBAR_H
#define EC_TOOLBAR_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stdio.h>

/* Leave room in CUI's 64-entry overflow menu for a divider per button. */
#define EC_TOOLBAR_MAX 32

typedef struct ec_toolbar_item {
    int command;
    bool hidden, separator;   /* separator before this button */
} ec_toolbar_item;

typedef struct ec_toolbar_config {
    bool custom;              /* all zero: factory layout; custom with no items: empty */
    int count;
    ec_toolbar_item items[EC_TOOLBAR_MAX];
} ec_toolbar_config;

typedef struct ec_toolbar_draft {
    int command, index;
    unsigned generation;
    char filter[64];
} ec_toolbar_draft;

void ec_toolbar_page_open(ec_toolbar_draft *draft);
void ec_toolbar_page(cui_ctx *ui, ec_toolbar_draft *draft, ec_toolbar_config *config, float height);
void ec_toolbar_read(ec_toolbar_config *config, const char *value);
void ec_toolbar_write(const ec_toolbar_config *config, FILE *f);

const ec_toolbar_item *ec_toolbar_items(const ec_toolbar_config *config, int *count);
const char *ec_toolbar_icon(int command);   /* NULL unless allowed and ready */
const char *ec_toolbar_tip(int command);

#endif
