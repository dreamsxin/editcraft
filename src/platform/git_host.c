/* Find Git in the user's toolchain, never by an implicit cwd lookup. */
#include "app/host.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <unistd.h>
#endif

#ifdef _WIN32
static bool ec_git_program(const wchar_t *path, char *out, size_t cap) {
    ec_host_stamp stamp;
    const wchar_t *ext = wcsrchr(path, L'.');
    if (!ext || _wcsicmp(ext, L".exe") || !path[0] || path[1] != ':' ||
        (path[2] != '/' && path[2] != '\\') || wcschr(path + 2, ':')) return false;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, out, (int)cap, NULL, NULL) &&
           ec_host_file_stamp(out, &stamp);
}
#endif

bool ec_host_git(char *out, size_t cap) {
#ifdef _WIN32
    const wchar_t *override = _wgetenv(L"EDITCRAFT_GIT");
    if (override && *override) return ec_git_program(override, out, cap);
    const wchar_t *path = _wgetenv(L"PATH");
    if (!path) return false;
    for (const wchar_t *end; *path; path = *end ? end + 1 : end) {
        end = path + wcscspn(path, L";");
        size_t len = (size_t)(end - path);
        if (len >= 2 && *path == L'"' && path[len - 1] == L'"') { path++; len -= 2; }
        if (len < 3 || len >= cap) continue;
        wchar_t *file = malloc((len + 1) * sizeof *file + sizeof L"git.exe");
        if (!file) return false;
        wmemcpy(file, path, len);
        file[len] = L'\\';
        wcscpy(file + len + 1, L"git.exe");
        bool found = ec_git_program(file, out, cap);
        free(file);
        if (found) return true;
    }
#else
    ec_host_stamp stamp;
    const char *override = getenv("EDITCRAFT_GIT");
    if (override && *override) {
        if (override[0] != '/' || strlen(override) >= cap) return false;
        strcpy(out, override);
        return !access(out, X_OK) && ec_host_file_stamp(out, &stamp);
    }
    const char *path = getenv("PATH");
    if (!path) return false;
    for (const char *end; *path; path = *end ? end + 1 : end) {
        end = path + strcspn(path, ":");
        size_t len = (size_t)(end - path);
        if (*path != '/' || len + sizeof "/git" > cap) continue;
        memcpy(out, path, len);
        strcpy(out + len, "/git");
        if (!access(out, X_OK) && ec_host_file_stamp(out, &stamp)) return true;
    }
#endif
    return false;
}
