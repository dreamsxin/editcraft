/* Register EditCraft as an Open with candidate for the current Windows user. */
#include "app/filetype.h"

#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define EC_ASSOC_PROGID L"EditCraft.Editor.Document.1"
#define EC_ASSOC_CLASS L"Software\\Classes\\" EC_ASSOC_PROGID
#define EC_ASSOC_CAPABILITIES L"Software\\EditCraft\\Explorer\\Capabilities"
#define EC_ASSOC_EXTENSIONS EC_ASSOC_CAPABILITIES L"\\FileAssociations"
#define EC_ASSOC_EXTENSION_CHARS L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-+#"

static bool ec_missing(LONG result) {
    return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND;
}

static LONG ec_put_value(HKEY key, const wchar_t *name, DWORD type, const void *value, DWORD size,
                         bool replace, bool *changed) {
    DWORD actual_type, actual_size = 0;
    LONG result = RegQueryValueExW(key, name, NULL, &actual_type, NULL, &actual_size);
    if (result == ERROR_SUCCESS) {
        if (actual_type == type && actual_size == size) {
            if (!size) return ERROR_SUCCESS;
            BYTE *actual = malloc(size);
            if (!actual) return ERROR_NOT_ENOUGH_MEMORY;
            result = RegQueryValueExW(key, name, NULL, &actual_type, actual, &actual_size);
            bool same = result == ERROR_SUCCESS && actual_type == type && actual_size == size &&
                        memcmp(actual, value, size) == 0;
            free(actual);
            if (same) return ERROR_SUCCESS;
            if (result != ERROR_SUCCESS && result != ERROR_MORE_DATA && !ec_missing(result)) return result;
        }
        if (!replace) return ERROR_ALREADY_EXISTS;
    } else if (!ec_missing(result)) return result;
    result = RegSetValueExW(key, name, 0, type, value, size);
    if (result == ERROR_SUCCESS) *changed = true;
    return result;
}

static LONG ec_put_path(const wchar_t *path, const wchar_t *name, const wchar_t *value,
                        bool replace, bool *changed) {
    HKEY key;
    LONG result = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, NULL);
    if (result == ERROR_SUCCESS) {
        result = ec_put_value(key, name, REG_SZ, value, (DWORD)((wcslen(value) + 1) * sizeof *value), replace, changed);
        RegCloseKey(key);
    }
    return result;
}

static LONG ec_register_app(bool *changed) {
    static const wchar_t suffix[] = L"\" -- \"%1\"";
    enum { PATH_CAP = 32768 };
    wchar_t *command = malloc((PATH_CAP + ARRAYSIZE(suffix) + 1) * sizeof *command);
    if (!command) return ERROR_NOT_ENOUGH_MEMORY;
    DWORD n = GetModuleFileNameW(NULL, command + 1, PATH_CAP);
    LONG result = ERROR_SUCCESS;
    if (!n) result = (LONG)GetLastError();
    else if (n == PATH_CAP) result = ERROR_FILENAME_EXCED_RANGE;
    /* Do not let a literal '%' in the program path become a shell placeholder. */
    else if (wcspbrk(command + 1, L"%\"")) result = ERROR_INVALID_NAME;
    else {
        command[0] = L'"';
        memcpy(command + n + 1, suffix, sizeof suffix);
        result = ec_put_path(EC_ASSOC_CLASS, NULL, L"EditCraft Document", false, changed);
        if (result == ERROR_SUCCESS)
            result = ec_put_path(EC_ASSOC_CAPABILITIES, L"ApplicationName", L"EditCraft", false, changed);
        if (result == ERROR_SUCCESS)
            result = ec_put_path(EC_ASSOC_CAPABILITIES, L"ApplicationDescription", L"EditCraft text editor", false, changed);
        if (result == ERROR_SUCCESS)
            result = ec_put_path(L"Software\\RegisteredApplications", L"EditCraft", EC_ASSOC_CAPABILITIES, false, changed);
        if (result == ERROR_SUCCESS)
            result = ec_put_path(EC_ASSOC_CLASS L"\\shell\\open\\command", NULL, command, true, changed);
    }
    free(command);
    return result;
}

static bool ec_extension_name(const char *ext, size_t length, wchar_t *name) {
    if (!length || length >= EC_FILE_TYPE_EXTS_MAX) return false;
    name[0] = L'.';
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)ext[i];
        if (!c || !wcschr(EC_ASSOC_EXTENSION_CHARS, c)) return false;
        name[i + 1] = c;
    }
    name[length + 1] = 0;
    return true;
}

static bool ec_extension_selected(const char *extensions, const wchar_t *name) {
    wchar_t selected[EC_FILE_TYPE_EXTS_MAX + 1];
    for (const char *ext = extensions; *ext;) {
        size_t length = strcspn(ext, ";");
        if (ec_extension_name(ext, length, selected) &&
            CompareStringOrdinal(name, -1, selected, -1, TRUE) == CSTR_EQUAL) return true;
        ext += length;
        if (*ext) ext++;
    }
    return false;
}

static LONG ec_open_with(const wchar_t *extension, bool enable, bool *changed) {
    /* Explorer's per-user hint leaves both the extension's class and UserChoice alone. */
    static const wchar_t prefix[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\";
    static const wchar_t suffix[] = L"\\OpenWithProgids";
    wchar_t path[ARRAYSIZE(prefix) + EC_FILE_TYPE_EXTS_MAX + ARRAYSIZE(suffix)];
    size_t length = wcslen(extension);
    memcpy(path, prefix, sizeof prefix - sizeof *prefix);
    memcpy(path + ARRAYSIZE(prefix) - 1, extension, length * sizeof *extension);
    memcpy(path + ARRAYSIZE(prefix) - 1 + length, suffix, sizeof suffix);

    HKEY key;
    REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE;
    LONG result;
    if (enable) {
        result = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, REG_OPTION_NON_VOLATILE, access, NULL, &key, NULL);
        if (result != ERROR_SUCCESS) return result;
        result = ec_put_value(key, EC_ASSOC_PROGID, REG_NONE, NULL, 0, false, changed);
    } else {
        result = RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, access, &key);
        if (ec_missing(result)) return ERROR_SUCCESS;
        if (result != ERROR_SUCCESS) return result;
        DWORD type, size = 0;
        result = RegQueryValueExW(key, EC_ASSOC_PROGID, NULL, &type, NULL, &size);
        if (result == ERROR_SUCCESS && type == REG_NONE && !size) {
            result = RegDeleteValueW(key, EC_ASSOC_PROGID);
            if (result == ERROR_SUCCESS) *changed = true;
        }
        if (ec_missing(result)) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return result;
}

static LONG ec_remove_stale(HKEY mappings, const char *extensions, bool *changed) {
    DWORD index = 0;
    for (;;) {
        wchar_t name[EC_FILE_TYPE_EXTS_MAX + 1], progid[ARRAYSIZE(EC_ASSOC_PROGID)];
        DWORD length = ARRAYSIZE(name), type, size = sizeof progid;
        LONG result = RegEnumValueW(mappings, index, name, &length, NULL, &type, (BYTE *)progid, &size);
        if (result == ERROR_NO_MORE_ITEMS) return ERROR_SUCCESS;
        if (result == ERROR_MORE_DATA) { index++; continue; }
        if (result != ERROR_SUCCESS) return result;
        if (type != REG_SZ || size != sizeof progid || memcmp(progid, EC_ASSOC_PROGID, size) != 0 ||
            length < 2 || name[0] != L'.' || wcsspn(name + 1, EC_ASSOC_EXTENSION_CHARS) != length - 1 ||
            ec_extension_selected(extensions, name)) {
            index++;
            continue;
        }
        result = ec_open_with(name, false, changed);
        if (result != ERROR_SUCCESS) return result;
        result = RegDeleteValueW(mappings, name);
        if (result == ERROR_SUCCESS) *changed = true;
        else if (!ec_missing(result)) return result;
    }
}

static LONG ec_sync_extensions(const char *extensions, bool *changed) {
    HKEY mappings;
    LONG result;
    REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE;
    if (*extensions) {
        result = ec_register_app(changed);
        if (result != ERROR_SUCCESS) return result;
        result = RegCreateKeyExW(HKEY_CURRENT_USER, EC_ASSOC_EXTENSIONS, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 access, NULL, &mappings, NULL);
    } else {
        result = RegOpenKeyExW(HKEY_CURRENT_USER, EC_ASSOC_EXTENSIONS, 0, access, &mappings);
        if (ec_missing(result)) return ERROR_SUCCESS;
    }
    if (result != ERROR_SUCCESS) return result;
    for (const char *ext = extensions; *ext && result == ERROR_SUCCESS;) {
        wchar_t name[EC_FILE_TYPE_EXTS_MAX + 1];
        size_t length = strcspn(ext, ";");
        if (!ec_extension_name(ext, length, name)) { result = ERROR_INVALID_DATA; break; }
        /* Record ownership before adding the hint so a retry can also remove it. */
        result = ec_put_value(mappings, name, REG_SZ, EC_ASSOC_PROGID, sizeof EC_ASSOC_PROGID, false, changed);
        if (result == ERROR_SUCCESS) result = ec_open_with(name, true, changed);
        ext += length;
        if (*ext) ext++;
    }
    if (result == ERROR_SUCCESS) result = ec_remove_stale(mappings, extensions, changed);
    RegCloseKey(mappings);
    /* Keep the app and its ProgID available for Windows defaults already pointing to EditCraft. */
    return result;
}

bool ec_file_types_apply_explorer(const char *extensions, char *error, size_t cap) {
    /* Serialize edits made by windows in the same desktop session. A retry
     * reconciles anything already written if an earlier operation failed. */
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\EditCraft.ExplorerRegistration");
    LONG result;
    bool changed = false;
    if (!mutex) result = (LONG)GetLastError();
    else {
        DWORD wait = WaitForSingleObject(mutex, 5000);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
            result = ec_sync_extensions(extensions, &changed);
            ReleaseMutex(mutex);
        } else result = wait == WAIT_TIMEOUT ? ERROR_BUSY : (LONG)GetLastError();
        CloseHandle(mutex);
    }
    if (changed) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    if (result != ERROR_SUCCESS && error && cap)
        snprintf(error, cap, "Windows Explorer registration failed (error %ld). Apply Preferences to retry.", result);
    return result == ERROR_SUCCESS;
}
