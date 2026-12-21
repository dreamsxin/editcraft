#ifndef EC_GIT_CLI_H
#define EC_GIT_CLI_H

#include <stdbool.h>

struct ec_app;
struct cui_ctx;
struct ec_git_job;

typedef struct ec_git_cli {
    struct ec_git_job *job;
    unsigned generation;
    bool open, approved, stop;
} ec_git_cli;

bool ec_git_command(struct ec_app *a, int cmd);
void ec_git_pending(struct cui_ctx *ui, struct ec_app *a);
void ec_git_dialog(struct cui_ctx *ui, struct ec_app *a);
void ec_git_free(struct ec_app *a);

#endif
