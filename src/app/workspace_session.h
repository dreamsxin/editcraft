#ifndef EC_WORKSPACE_SESSION_H
#define EC_WORKSPACE_SESSION_H

#include <stdbool.h>
#include <stddef.h>

struct ec_app;
struct ec_workspace_reload;

typedef struct ec_workspace_session {
    struct ec_workspace_reload *reload;
} ec_workspace_session;

bool ec_workspace_session_command(struct ec_app *a, int cmd);
void ec_workspace_session_answer(struct ec_app *a, int answer);
void ec_workspace_session_pending(struct ec_app *a);
void ec_workspace_session_free(struct ec_app *a);

/* The document portion of an exported workspace or the startup session. */
#define EC_WORKSPACE_FILES 256

typedef struct ec_workspace_entry {
    char *path;
    size_t anchor, caret, top;
} ec_workspace_entry;

typedef struct ec_workspace_snapshot {
    ec_workspace_entry files[EC_WORKSPACE_FILES];
    int count, active;
} ec_workspace_snapshot;

bool ec_workspace_snapshot_read(ec_workspace_snapshot *snapshot, const char *path, bool startup_session);
bool ec_workspace_snapshot_write(const struct ec_app *a, const char *path);
void ec_workspace_snapshot_free(ec_workspace_snapshot *snapshot);

#endif
