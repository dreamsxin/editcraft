#ifndef EC_USER_TOOLS_H
#define EC_USER_TOOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EC_TOOL_GROUPS 10
#define EC_TOOLS_PER_GROUP 20
#define EC_TOOL_OUTPUT_MAX (4u * 1024u * 1024u)

typedef struct ec_tool_process ec_tool_process;
typedef struct ec_tool_config ec_tool_config;
typedef struct ec_tool_job ec_tool_job;
struct cui_ctx;
struct ec_app;

typedef struct ec_user_tools {
    ec_tool_config *config, *draft;
    ec_tool_job *job, *background;
    /* Native path handoff, replaceable by the headless self-test. */
    bool (*open_help_file)(const char *path);
    int group, entry, request, request_group;
    uint64_t request_serial;
    /* Session consent and one bounded batch. Never part of user-tools.cfg. */
    bool auto_enabled;
    int auto_group, auto_next;
    uint64_t auto_serial;
    unsigned generation;
    bool open, commit, browse, pattern_open, pre_open;
    bool prompt_open, window_open, has_prompt, has_window, stop_pending;
    char prompt[1024], window_path[1024], error[192];
    int window_index;
} ec_user_tools;

void ec_user_tools_init(struct ec_app *a);
void ec_user_tools_free(struct ec_app *a);
void ec_user_tools_open(struct ec_app *a);
bool ec_user_tools_dialog_open(const struct ec_app *a);
void ec_user_tools_dialogs(struct cui_ctx *ui, struct ec_app *a);
void ec_user_tools_pending(struct cui_ctx *ui, struct ec_app *a);
int ec_user_tools_active_group(const struct ec_app *a);
const char *ec_user_tools_group_name(const struct ec_app *a, int index);
int ec_user_tools_count(const struct ec_app *a);
const char *ec_user_tools_label(const struct ec_app *a, int index);
/* A CUI icon string, or NULL for the default numbered toolbar button. */
const char *ec_user_tools_icon(const struct ec_app *a, int index);
void ec_user_tools_select(struct ec_app *a, int index);
void ec_user_tools_run(struct ec_app *a, int index);
void ec_user_tools_stop(struct ec_app *a);
/* Only the explicit Enable Auto Run Groups command grants session consent.
 * Notify once after a new local file is attached (saved=false) or a local
 * write succeeds (saved=true). Dispatch is deferred to user_tools_pending. */
void ec_user_tools_toggle_auto(struct ec_app *a);
void ec_user_tools_event(struct cui_ctx *ui, struct ec_app *a, int index, bool saved);

/* Private platform runner. argv[0] names an executable by its full path.
 * The caller owns argv and input. No command string is passed to a shell.
 * FILTER sends stdin from memory and captures stdout and stderr separately.
 * CAPTURE collects stdout and stderr together; stdin has no interactive input. */
typedef enum ec_tool_mode {
    EC_TOOL_RUN, EC_TOOL_HIDDEN, EC_TOOL_CAPTURE, EC_TOOL_FILTER
} ec_tool_mode;

ec_tool_process *ec_tool_host_start(const char *const *argv, const char *cwd,
                                    ec_tool_mode mode, const char *input, size_t len,
                                    char *error, size_t cap);
typedef void (*ec_tool_output_fn)(void *user, const char *bytes, size_t len, bool diagnostic);
/* Drains available data within a bounded amount of work. Returns true when
 * the direct child has ended and any remaining output has been read. */
bool ec_tool_host_poll(ec_tool_process *process, ec_tool_output_fn output, void *user,
                       unsigned long *exit_code);
void ec_tool_host_stop(ec_tool_process *process);
void ec_tool_host_free(ec_tool_process *process);
/* UTF-8 to/from the Windows system code page. The result is malloc'd. */
char *ec_tool_host_ansi(const char *text, size_t len, bool to_utf8, size_t *out_len);

#endif
