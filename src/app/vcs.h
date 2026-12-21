#ifndef EC_VCS_H
#define EC_VCS_H

#include <cui/cui.h>
#include <stdbool.h>
#include <stddef.h>

struct ec_app;
struct ec_vcs_request;
struct ec_vcs_child;

typedef struct ec_vcs {
    bool git, open;
    bool cli;                       /* system Git selected by the app */
    unsigned generation;
    struct ec_vcs_request *request;
    struct ec_vcs_child *children;
    /* The headless self-test receives the exact argv instead of starting a GUI. */
    bool (*launch)(const char *const *argv, const char *cwd, char *error, size_t cap);
} ec_vcs;

bool ec_vcs_command(struct ec_app *a, int cmd);
bool ec_vcs_can_run(const struct ec_app *a, int cmd);
void ec_vcs_pending(cui_ctx *ui, struct ec_app *a);
void ec_vcs_dialog(cui_ctx *ui, struct ec_app *a);
void ec_vcs_free(struct ec_app *a);

#endif
