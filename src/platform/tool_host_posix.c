#define _POSIX_C_SOURCE 200809L
#include "app/usertools.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct ec_tool_process {
    pid_t pid;
    int out, err;
    unsigned long code;
    bool group, exited;
};

static void ec_tool_close_fd(int *fd) {
    if (*fd >= 0) { close(*fd); *fd = -1; }
}

/* The editor may have been launched with one or more standard streams closed. */
static int ec_tool_private_fd(int fd) {
    return fd >= 0 ? fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1) : -1;
}

static bool ec_tool_pipe(int fds[2], bool stream) {
    int pair[2];
    if (pipe(pair) < 0) return false;
    fds[0] = ec_tool_private_fd(pair[0]);
    fds[1] = ec_tool_private_fd(pair[1]);
    int error = errno;
    close(pair[0]);
    close(pair[1]);
    errno = error;
    return fds[0] >= 0 && fds[1] >= 0 && (!stream || fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);
}

static int ec_tool_input(const char *input, size_t len) {
    if (!len) {
        int raw = open("/dev/null", O_RDWR);
        int fd = ec_tool_private_fd(raw);
        if (raw >= 0) close(raw);
        return fd;
    }
    FILE *file = tmpfile();
    if (!file) return -1;
    int fd = -1;
    if (fwrite(input, 1, len, file) == len && fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0)
        fd = ec_tool_private_fd(fileno(file));
    int error = errno;
    fclose(file);
    errno = error;
    return fd;
}

static void ec_tool_exec(const char *const *argv, const char *cwd, bool capture,
                         int in, int out, int err, int ready) {
    if ((!capture || setpgid(0, 0) == 0) &&
        (in < 0 || dup2(in, STDIN_FILENO) >= 0) &&
        (out < 0 || dup2(out, STDOUT_FILENO) >= 0) &&
        (err < 0 || dup2(err, STDERR_FILENO) >= 0) &&
        (!cwd || chdir(cwd) == 0)) execv(argv[0], (char *const *)argv);
    int error = errno;
    while (write(ready, &error, sizeof error) < 0 && errno == EINTR) {}
    _exit(127);
}

ec_tool_process *ec_tool_host_start(const char *const *argv, const char *cwd,
                                    ec_tool_mode mode, const char *input, size_t len,
                                    char *error, size_t cap) {
    int ready[2] = { -1, -1 }, out[2] = { -1, -1 }, err[2] = { -1, -1 };
    int in = -1, null_device = -1, failure = 0;
    bool capture = mode == EC_TOOL_CAPTURE || mode == EC_TOOL_FILTER;
    ec_tool_process *p = calloc(1, sizeof *p);
    if (!p) { failure = ENOMEM; goto cleanup; }
    if (!argv || !argv[0] || argv[0][0] != '/') { failure = EINVAL; goto cleanup; }
    if (!ec_tool_pipe(ready, false) || (capture && !ec_tool_pipe(out, true)) ||
        (mode == EC_TOOL_FILTER && !ec_tool_pipe(err, true))) { failure = errno; goto cleanup; }
    if (capture || mode == EC_TOOL_HIDDEN) {
        null_device = ec_tool_input(NULL, 0);
        if (null_device < 0) { failure = errno; goto cleanup; }
    }
    if (mode == EC_TOOL_FILTER && len) {
        in = ec_tool_input(input, len);
        if (in < 0) { failure = errno; goto cleanup; }
    }
    p->pid = fork();
    if (p->pid < 0) { failure = errno; goto cleanup; }
    if (p->pid == 0) ec_tool_exec(argv, cwd, capture, in >= 0 ? in : null_device,
                                 capture ? out[1] : null_device,
                                 mode == EC_TOOL_FILTER ? err[1] : capture ? out[1] : null_device, ready[1]);
    ec_tool_close_fd(&ready[1]);
    ssize_t n;
    do { n = read(ready[0], &failure, sizeof failure); } while (n < 0 && errno == EINTR);
    if (n) {
        if (n < 0) failure = errno;
        while (waitpid(p->pid, NULL, 0) < 0 && errno == EINTR) {}
        goto cleanup;
    }
    p->out = out[0]; out[0] = -1;
    p->err = err[0]; err[0] = -1;
    p->group = capture;
cleanup:
    ec_tool_close_fd(&ready[0]); ec_tool_close_fd(&ready[1]);
    ec_tool_close_fd(&out[0]); ec_tool_close_fd(&out[1]);
    ec_tool_close_fd(&err[0]); ec_tool_close_fd(&err[1]);
    ec_tool_close_fd(&in); ec_tool_close_fd(&null_device);
    if (failure) {
        if (error && cap) snprintf(error, cap, "Could not start the tool (%s).", strerror(failure));
        free(p);
        return NULL;
    }
    return p;
}

static void ec_tool_drain(int *fd, bool exited, ec_tool_output_fn output, void *user, bool diagnostic) {
    char bytes[8192];
    for (int i = 0; *fd >= 0 && i < 16; i++) {
        ssize_t n = read(*fd, bytes, sizeof bytes);
        if (n > 0) { if (output) output(user, bytes, (size_t)n, diagnostic); continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && !exited) return;
        ec_tool_close_fd(fd);
    }
}

bool ec_tool_host_poll(ec_tool_process *p, ec_tool_output_fn output, void *user,
                       unsigned long *exit_code) {
    if (!p->exited) {
        int status;
        pid_t result = waitpid(p->pid, &status, WNOHANG);
        if (result > 0) {
            p->exited = true;
            p->code = WIFEXITED(status) ? (unsigned long)WEXITSTATUS(status) :
                      WIFSIGNALED(status) ? 128ul + (unsigned long)WTERMSIG(status) : 1;
        } else if (result < 0 && errno != EINTR) { p->exited = true; p->code = 1; }
    }
    ec_tool_drain(&p->out, p->exited, output, user, false);
    ec_tool_drain(&p->err, p->exited, output, user, true);
    if (!p->exited || p->out >= 0 || p->err >= 0) return false;
    if (exit_code) *exit_code = p->code;
    return true;
}

void ec_tool_host_stop(ec_tool_process *p) {
    if (p && !p->exited) kill(p->group ? -p->pid : p->pid, SIGKILL);
}

void ec_tool_host_free(ec_tool_process *p) {
    if (!p) return;
    ec_tool_close_fd(&p->out);
    ec_tool_close_fd(&p->err);
    if (p->group && !p->exited) {
        ec_tool_host_stop(p);
        while (waitpid(p->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    free(p);
}

char *ec_tool_host_ansi(const char *text, size_t len, bool to_utf8, size_t *out_len) {
    (void)text; (void)len; (void)to_utf8; (void)out_len;
    return NULL;
}
