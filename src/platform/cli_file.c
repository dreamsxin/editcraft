/* Binary I/O for offline CLI edits. The sibling is both staging file and
 * lock: never truncate it, and never clean up a failed exclusive create. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "app/cli_file.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define EC_CLI_LIMIT (16u * 1024u * 1024u)

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>

typedef wchar_t path_char;
typedef HANDLE file_handle;
static const wchar_t suffix[] = L".editcraft.tmp";

/* FileRenameInfo needs an absolute destination. Exclude device namespaces,
 * alternate streams and leaf spellings that lose the suffix under Win32
 * normalization. */
static int native_path(const char *path, wchar_t **out) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (n <= 1 || n > 32768) return EC_CLI_INVALID;
    wchar_t *wide = malloc((size_t)n * sizeof *wide);
    if (!wide) return EC_CLI_IO;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, n) ||
        wcschr(L". /\\:", wide[n - 2])) {
        free(wide);
        return EC_CLI_INVALID;
    }
    DWORD cap = GetFullPathNameW(wide, 0, NULL, NULL);
    wchar_t *full = cap && cap <= 32768 ? malloc(cap * sizeof *full) : NULL;
    DWORD used = full ? GetFullPathNameW(wide, cap, full, NULL) : 0;
    free(wide);
    if (!used || used >= cap) { free(full); return EC_CLI_IO; }
    if (!wcsncmp(full, L"\\\\.\\", 4) || !wcsncmp(full, L"\\\\?\\", 4) ||
        wcschr(full + (full[1] == L':' ? 2 : 0), L':')) {
        free(full);
        return EC_CLI_INVALID;
    }
    *out = full;
    return 0;
}

static int win_error(DWORD error, bool editing) {
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ||
        error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION ||
        (editing && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)))
        return EC_CLI_CONFLICT;
    return EC_CLI_IO;
}

static int open_source(const wchar_t *path, bool editing, HANDLE *file, size_t *len, unsigned *mode) {
    DWORD bad = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE;
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return win_error(GetLastError(), editing);
    if (attr & bad) return EC_CLI_INVALID;
    if (editing && (attr & FILE_ATTRIBUTE_READONLY)) return EC_CLI_IO;
    HANDLE h = CreateFileW(path, GENERIC_READ | (editing ? FILE_WRITE_DATA : 0), FILE_SHARE_READ,
                           NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return win_error(GetLastError(), editing);
    BY_HANDLE_FILE_INFORMATION info;
    int rc = 0;
    if (GetFileType(h) != FILE_TYPE_DISK) rc = EC_CLI_INVALID;
    else if (!GetFileInformationByHandle(h, &info)) rc = EC_CLI_IO;
    else if ((info.dwFileAttributes & bad) || info.nNumberOfLinks != 1 ||
             info.nFileSizeHigh || info.nFileSizeLow > EC_CLI_LIMIT) rc = EC_CLI_INVALID;
    else if (editing && (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY)) rc = EC_CLI_IO;
    else {
        *file = h;
        *len = info.nFileSizeLow;
        *mode = 0;
        return 0;
    }
    CloseHandle(h);
    return rc;
}

static int read_part(HANDLE h, char *data, size_t len) {
    DWORD got;
    if (!ReadFile(h, data, (DWORD)len, &got, NULL)) return -1;
    return (int)got;
}

static int close_source(HANDLE h) { return CloseHandle(h) ? 0 : EC_CLI_IO; }

static int write_stage(HANDLE h, const char *data, size_t len, unsigned mode) {
    (void)mode;
    while (len) {
        DWORD wrote;
        if (!WriteFile(h, data, (DWORD)len, &wrote, NULL) || !wrote) return EC_CLI_IO;
        data += wrote;
        len -= wrote;
    }
    return FlushFileBuffers(h) ? 0 : EC_CLI_IO;
}

/* Rename and discard by handle so there is no close/reopen window on the
 * staging name. Without ReplaceIfExists the filesystem enforces create-only. */
static int install(HANDLE h, const wchar_t *path, bool replace) {
    size_t bytes = wcslen(path) * sizeof *path;
    DWORD size = (DWORD)(sizeof(FILE_RENAME_INFO) + bytes);
    FILE_RENAME_INFO *info = calloc(1, size);
    if (!info) return EC_CLI_IO;
    info->ReplaceIfExists = replace ? TRUE : FALSE;
    info->FileNameLength = (DWORD)bytes;
    memcpy(info->FileName, path, bytes);
    int rc = 0;
    if (!SetFileInformationByHandle(h, FileRenameInfo, info, size)) {
        rc = win_error(GetLastError(), false);
        if (!replace && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) rc = EC_CLI_CONFLICT;
    }
    free(info);
    return rc;
}

#else
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

typedef char path_char;
typedef int file_handle;
static const char suffix[] = ".editcraft.tmp";

static int native_path(const char *path, char **out) {
    if (path[strlen(path) - 1] == '/') return EC_CLI_INVALID;
    *out = strdup(path);
    return *out ? 0 : EC_CLI_IO;
}

static int source_error(bool editing) {
    if (errno == ELOOP) return EC_CLI_INVALID;
    if (editing && errno == ENOENT) return EC_CLI_CONFLICT;
    return EC_CLI_IO;
}

static int check_source(const struct stat *st, bool editing) {
    if (!S_ISREG(st->st_mode) || st->st_nlink != 1 || st->st_size < 0 ||
        st->st_size > (off_t)EC_CLI_LIMIT) return EC_CLI_INVALID;
    if (editing && (st->st_mode & (S_ISUID | S_ISGID))) return EC_CLI_INVALID;
    if (editing && !(st->st_mode & 0222)) return EC_CLI_IO;
    return 0;
}

static int open_source(const char *path, bool editing, int *file, size_t *len, unsigned *mode) {
    struct stat st;
    if (lstat(path, &st) != 0) return source_error(editing);
    int rc = check_source(&st, editing);
    if (rc) return rc;
    /* Check actual write access without truncating. Never block on a FIFO
     * substituted after lstat, and check the opened object again. */
    int fd = open(path, (editing ? O_RDWR : O_RDONLY) | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return source_error(editing);
    if (fstat(fd, &st) != 0) { close(fd); return EC_CLI_IO; }
    rc = check_source(&st, editing);
    if (rc) { close(fd); return rc; }
    *file = fd;
    *len = (size_t)st.st_size;
    *mode = (unsigned)(st.st_mode & 0777);
    return 0;
}

static int read_part(int fd, char *data, size_t len) {
    ssize_t got;
    do { got = read(fd, data, len); } while (got < 0 && errno == EINTR);
    return (int)got;
}

static int close_source(int fd) { return close(fd) == 0 ? 0 : EC_CLI_IO; }

static int write_stage(int fd, const char *data, size_t len, unsigned mode) {
    while (len) {
        ssize_t wrote = write(fd, data, len);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) return EC_CLI_IO;
        data += wrote;
        len -= (size_t)wrote;
    }
    /* Only copy ordinary rwx bits, after writing the private staging file. */
    if (mode && fchmod(fd, (mode_t)mode) != 0) return EC_CLI_IO;
    return fsync(fd) == 0 ? 0 : EC_CLI_IO;
}

static bool same_stage(const char *temp, const struct stat *created) {
    struct stat st;
    return lstat(temp, &st) == 0 && st.st_dev == created->st_dev && st.st_ino == created->st_ino;
}
#endif

/* A size taken before reading is a bound, not proof of EOF. Probe one more
 * byte to catch growth, including an append to an initially empty file. */
static int snapshot(const path_char *path, const char *before, size_t before_len,
                    char **data, size_t *len, unsigned *mode) {
    file_handle file;
    size_t size, used = 0;
    int rc = open_source(path, before != NULL, &file, &size, mode);
    if (rc) return rc;
    if (before && size != before_len) rc = EC_CLI_CONFLICT;
    char *buf = rc ? NULL : malloc(size + 1);
    if (!rc && !buf) rc = EC_CLI_IO;
    while (!rc && used <= size) {
        int got = read_part(file, buf + used, size + 1 - used);
        if (got < 0) { rc = EC_CLI_IO; break; }
        if (!got) break;
        used += (size_t)got;
    }
    if (close_source(file) && !rc) rc = EC_CLI_IO;
    if (!rc && used > EC_CLI_LIMIT) rc = EC_CLI_INVALID;
    if (!rc && (used != size || (before && memcmp(buf, before, size)))) rc = EC_CLI_CONFLICT;
    if (rc || before) free(buf);
    else {
        buf[size] = '\0';
        *data = buf;
        *len = size;
    }
    return rc;
}

int ec_cli_read(const char *path, char **data, size_t *len) {
    path_char *name = NULL;
    unsigned mode;
    if (!data || !len) return EC_CLI_INVALID;
    *data = NULL;
    *len = 0;
    if (!path || !*path) return EC_CLI_INVALID;
    int rc = native_path(path, &name);
    if (!rc) rc = snapshot(name, NULL, 0, data, len, &mode);
    free(name);
    return rc;
}

static int publish_locked(const path_char *path, const path_char *temp, const char *before,
                          size_t before_len, const char *after, size_t after_len) {
#ifdef _WIN32
    HANDLE file = CreateFileW(temp, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE) return win_error(GetLastError(), false);
#else
    int file = open(temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (file < 0) return errno == EEXIST ? EC_CLI_CONFLICT : EC_CLI_IO;
    struct stat created;
    if (fstat(file, &created) != 0) { unlink(temp); close(file); return EC_CLI_IO; }
#endif
    unsigned mode = 0, current = 0;
    int rc = before ? snapshot(path, before, before_len, NULL, NULL, &mode) : 0;
    if (!rc) rc = write_stage(file, after, after_len, mode);
    if (!rc && before) {
        rc = snapshot(path, before, before_len, NULL, NULL, &current);
        if (!rc && current != mode) rc = EC_CLI_CONFLICT;
    }
#ifdef _WIN32
    if (!rc) rc = install(file, path, before != NULL);
    if (rc) {
        FILE_DISPOSITION_INFO discard = { TRUE };
        SetFileInformationByHandle(file, FileDispositionInfo, &discard, sizeof discard);
    }
    CloseHandle(file);
#else
    struct stat ready;
    if (!rc && fstat(file, &ready) != 0) rc = EC_CLI_IO;
    if (!rc && (ready.st_nlink != 1 || ready.st_size != (off_t)after_len ||
                (mode && (ready.st_mode & 07777) != mode))) rc = EC_CLI_CONFLICT;
    if (close(file) != 0 && !rc) rc = EC_CLI_IO;
    if (!same_stage(temp, &created)) return EC_CLI_CONFLICT;
    if (!rc && before) {
        if (rename(temp, path) == 0) return 0;
        rc = EC_CLI_IO;
    } else if (!rc && link(temp, path) != 0) {
        rc = errno == EEXIST ? EC_CLI_CONFLICT : EC_CLI_IO;
    }
    if (same_stage(temp, &created) && unlink(temp) != 0 && !rc) rc = EC_CLI_IO;
#endif
    return rc;
}

int ec_cli_publish(const char *path, const char *before, size_t before_len,
                   const char *after, size_t after_len) {
    path_char *name = NULL;
    if (!path || !*path || (!before && before_len) || (!after && after_len) ||
        before_len > EC_CLI_LIMIT || after_len > EC_CLI_LIMIT) return EC_CLI_INVALID;
    int rc = native_path(path, &name);
    if (rc) return rc;
#ifdef _WIN32
    size_t bytes = wcslen(name) * sizeof *name;
#else
    size_t bytes = strlen(name);
#endif
    path_char *temp = malloc(bytes + sizeof suffix);
    if (!temp) { free(name); return EC_CLI_IO; }
    memcpy(temp, name, bytes);
    memcpy((char *)temp + bytes, suffix, sizeof suffix);
    rc = publish_locked(name, temp, before, before_len, after, after_len);
    free(temp);
    free(name);
    return rc;
}
