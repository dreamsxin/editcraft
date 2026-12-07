/* POSIX metadata checks. The optional lock is advisory and non-blocking. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE

#include "app/filechanges.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool ec_info(const char *path, bool lock, struct stat *info, int *error) {
    if (!lock) {
        if (stat(path, info) == 0) return S_ISREG(info->st_mode);
        *error = errno;
        return false;
    }
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        *error = errno;
        return false;
    }
    struct flock guard = { .l_type = F_RDLCK, .l_whence = SEEK_SET };
    bool ok = fcntl(fd, F_SETLK, &guard) == 0 && fstat(fd, info) == 0 && S_ISREG(info->st_mode);
    close(fd);
    return ok;
}

ec_filechange_sample ec_host_filechange_probe(const char *path, bool lock) {
    ec_filechange_sample result = { 0 };
    struct stat info;
    int error = 0;
    if (ec_info(path, lock, &info, &error)) {
        result.presence = EC_FILECHANGE_PRESENT;
#if defined(__APPLE__)
        result.stamp.written = (unsigned long long)info.st_mtimespec.tv_sec * 1000000000ull + (unsigned long long)info.st_mtimespec.tv_nsec;
#elif defined(st_mtime)
        result.stamp.written = (unsigned long long)info.st_mtim.tv_sec * 1000000000ull + (unsigned long long)info.st_mtim.tv_nsec;
#else
        result.stamp.written = (unsigned long long)info.st_mtime;
#endif
        result.stamp.size = (unsigned long long)info.st_size;
    } else if (error == ENOENT || error == ENOTDIR) {
        result.presence = EC_FILECHANGE_MISSING;
    }
    return result;
}

bool ec_host_filechange_same_path(const char *a, const char *b) {
    struct stat left, right;
    return strcmp(a, b) == 0 || (stat(a, &left) == 0 && stat(b, &right) == 0 &&
                                left.st_dev == right.st_dev && left.st_ino == right.st_ino);
}
