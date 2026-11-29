#include "core/ec_cliptext.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static char *ec__copy(const char *text, size_t len) {
    char *result = malloc(len + 1);
    if (result) {
        memcpy(result, text, len);
        result[len] = 0;
    }
    return result;
}

void ec_clip_library_free(ec_clip_library *library) {
    for (size_t i = 0; i < library->count; i++) {
        free(library->entries[i].name);
        free(library->entries[i].body);
    }
    free(library->entries);
    free(library->title);
    *library = (ec_clip_library){0};
}

static bool ec__add(ec_clip_library *library, const char *title, size_t title_len,
                    const char *body, size_t body_len, size_t *capacity) {
    if (!title_len || library->count == INT_MAX) return false;
    if (library->count == *capacity) {
        size_t cap = *capacity ? *capacity * 2 : 16;
        if (cap > SIZE_MAX / sizeof *library->entries) return false;
        ec_clip_entry *next = realloc(library->entries, cap * sizeof *next);
        if (!next) return false;
        library->entries = next;
        *capacity = cap;
    }
    ec_clip_entry *entry = &library->entries[library->count++];
    entry->name = ec__copy(title, title_len);
    entry->body = body_len ? ec__copy(body, body_len) : ec__copy(title, title_len);
    return entry->name && entry->body;
}

static int ec__compare(const void *a, const void *b) {
    const ec_clip_entry *left = a, *right = b;
    return strcmp(left->name, right->name);
}

static bool ec__prefix(const char *text, size_t len, const char *prefix) {
    size_t n = strlen(prefix);
    return n <= len && memcmp(text, prefix, n) == 0;
}

bool ec_clip_library_parse(ec_clip_library *library, const char *text, size_t len) {
    ec_clip_library parsed = {0};
    size_t cursor = 0, capacity = 0, title_len = 0, begin = 0, end = 0;
    const char *title = NULL;
    bool sort = false, header = true;
    if (!text || memchr(text, 0, len) || !ec_utf8_valid(text, len)) return false;
    if (len >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0) cursor = 3;
    while (cursor < len) {
        size_t line = cursor;
        while (cursor < len && text[cursor] != '\r' && text[cursor] != '\n') cursor++;
        size_t length = cursor - line;
        int term;
        ec_eol_at(text, len, cursor, &term);
        cursor += (size_t)term;
        if (!parsed.title) {
            if (!ec__prefix(text + line, length, "#TITLE=") || length == 7) goto fail;
            parsed.title = ec__copy(text + line + 7, length - 7);
            if (!parsed.title) goto fail;
        } else if (ec__prefix(text + line, length, "#T=") || (length == 1 && text[line] == '#')) {
            if (title && !ec__add(&parsed, title, title_len, text + begin, end - begin, &capacity)) goto fail;
            header = false;
            title = length == 1 ? NULL : text + line + 3;
            title_len = length == 1 ? 0 : length - 3;
            begin = end = cursor;
        } else if (title) {
            end = line + length;
        } else if (header && length == 7 && ec__prefix(text + line, length, "#SORT=")) {
            sort = text[line + 6] == 'y' || text[line + 6] == 'Y';
        }
    }
    if (!parsed.title || (title && !ec__add(&parsed, title, title_len, text + begin, end - begin, &capacity))) goto fail;
    if (sort && parsed.count > 1) qsort(parsed.entries, parsed.count, sizeof *parsed.entries, ec__compare);
    ec_clip_library_free(library);
    *library = parsed;
    return true;

fail:
    ec_clip_library_free(&parsed);
    return false;
}
