#ifndef EC_PROJECTS_H
#define EC_PROJECTS_H

#include "app/project_edit.h"

#define EC_PROJECT_INIS 20

typedef struct ec_projects {
    ec_project_book book;
    ec_project_edit edit;
    char *ini[EC_PROJECT_INIS];
    int count, select_pending;       /* one-based selection from the tabs popup */
    bool open, reveal;
    int dialog, row, pending;
    unsigned generation;
    char value[EC_PATH_MAX], error[256];
    uint64_t *closing;
    int closing_count;
} ec_projects;

void ec_projects_init(struct ec_app *a);
void ec_projects_free(ec_projects *p);
const ec_project *ec_projects_active(const struct ec_app *a);
char *ec_projects_directory(const struct ec_app *a); /* caller frees */
bool ec_projects_commit(struct ec_app *a, ec_project_book *draft, char *error, size_t cap);
bool ec_projects_add_path(const ec_project_book *book, ec_project *project, const char *path, bool dir);
void ec_projects_open_item(struct ec_app *a, const ec_project_book *book, int project, int item);
bool ec_projects_command(struct ec_app *a, int cmd);
void ec_project_tab_menu(cui_ctx *ui, struct ec_app *a);
void ec_projects_pending(struct ec_app *a);
void ec_projects_dialog(cui_ctx *ui, struct ec_app *a);
bool ec_projects_register(ec_projects *p, const char *path);
bool ec_projects_start(struct ec_app *a, const char *ini, const char *name, bool load);
bool ec_projects_closing(const struct ec_app *a, uint64_t serial);
void ec_app_close_project(struct ec_app *a);

#endif
