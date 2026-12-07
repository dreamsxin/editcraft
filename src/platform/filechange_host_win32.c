/* Windows metadata checks. The optional sharing mode denies writes and
 * deletion only until the metadata handle is closed. */
#include "app/filechanges.h"

#include <windows.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t *ec_wide_path(const char *path) {
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide = len > 0 ? malloc((size_t)len * sizeof *wide) : NULL;
    if (wide && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, len)) {
        free(wide);
        wide = NULL;
    }
    return wide;
}

static bool ec_info(const wchar_t *path, bool lock, BY_HANDLE_FILE_INFORMATION *info, DWORD *error) {
    DWORD share = lock ? FILE_SHARE_READ : FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE file = CreateFileW(path, lock ? GENERIC_READ : 0, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return false;
    }
    bool ok = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, info) &&
              !(info->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(file);
    return ok;
}

ec_filechange_sample ec_host_filechange_probe(const char *path, bool lock) {
    ec_filechange_sample result = { 0 };
    wchar_t *wide = ec_wide_path(path);
    BY_HANDLE_FILE_INFORMATION info;
    DWORD error = 0;
    if (wide && ec_info(wide, lock, &info, &error)) {
        result.presence = EC_FILECHANGE_PRESENT;
        result.stamp.written = ((unsigned long long)info.ftLastWriteTime.dwHighDateTime << 32) | info.ftLastWriteTime.dwLowDateTime;
        result.stamp.size = ((unsigned long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    } else if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        result.presence = EC_FILECHANGE_MISSING;
    }
    free(wide);
    return result;
}

bool ec_host_filechange_same_path(const char *a, const char *b) {
    if (strcmp(a, b) == 0) return true;
    char *full_a = ec_host_full_path(a), *full_b = ec_host_full_path(b);
    wchar_t *wide_a = ec_wide_path(full_a ? full_a : a), *wide_b = ec_wide_path(full_b ? full_b : b);
    bool same = false;
    if (wide_a && wide_b) {
        BY_HANDLE_FILE_INFORMATION left, right;
        DWORD error = 0;
        same = wcscmp(wide_a, wide_b) == 0;
        if (!same && ec_info(wide_a, false, &left, &error) && ec_info(wide_b, false, &right, &error)) {
            same = left.dwVolumeSerialNumber == right.dwVolumeSerialNumber &&
                   (left.nFileIndexHigh || left.nFileIndexLow) &&
                   left.nFileIndexHigh == right.nFileIndexHigh && left.nFileIndexLow == right.nFileIndexLow;
        }
    }
    free(wide_a);
    free(wide_b);
    free(full_a);
    free(full_b);
    return same;
}
