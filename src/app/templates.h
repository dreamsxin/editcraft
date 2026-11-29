#ifndef EC_TEMPLATES_H
#define EC_TEMPLATES_H

#include "app/workspace.h"

#define EC_TEMPLATE_MAX 20
#define EC_TEMPLATE_NAME_MAX 80

typedef struct ec_template {
    char name[EC_TEMPLATE_NAME_MAX];
    char path[EC_PATH_MAX];
} ec_template;

typedef struct ec_templates {
    ec_template entries[EC_TEMPLATE_MAX];
    int count;
} ec_templates;

struct ec_app;
void ec_templates_defaults(ec_templates *templates);
bool ec_template_add(ec_templates *templates, const char *name, const char *path);
bool ec_template_valid(const ec_template *entry);
char *ec_template_resolve(const struct ec_app *a, const char *path);
bool ec_template_create(struct ec_app *a, int index);

#endif
