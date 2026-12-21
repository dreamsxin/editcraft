#define EC_SPELL_INTERNAL
#include "app/spell_dict.h"
#include "app/host.h"
#include "core/ec_doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Keep the two file buffers alive: the sorted index points into them. */
struct ec_spell_dict {
    char *data[2];
    const char **words;
    size_t count, capacity;
#ifdef _WIN32
    ec_spell_native *native;
#endif
};

enum { EC_SPELL_FILE_MAX = 8 * 1024 * 1024, EC_SPELL_WORDS_MAX = 512 * 1024 };

static bool ec_spell_absolute(const char *path) {
#ifdef _WIN32
    bool drive = (*path >= 'A' && *path <= 'Z') || (*path >= 'a' && *path <= 'z');
    return strlen(path) >= 3 && ((drive && path[1] == ':' && strchr("/\\", path[2])) ||
                                (strchr("/\\", path[0]) && strchr("/\\", path[1])));
#else
    return path[0] == '/';
#endif
}

/* Always fold with the same alphabet regardless of the user's C locale. */
static void ec_spell_fold(char *s) {
    for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s = (char)(*s + ('a' - 'A'));
}

static int ec_spell_compare(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static const char *ec_spell_load(ec_spell_dict *dict, int slot, const char *path) {
    ec_host_stamp stamp;
    if (!ec_spell_absolute(path)) return "Use an absolute word list path.";
    if (!ec_host_file_stamp(path, &stamp)) return "Cannot access the word list.";
    if (stamp.size > EC_SPELL_FILE_MAX) return "Word list exceeds 8 MiB.";
    size_t len = (size_t)stamp.size;
    char *data = dict->data[slot] = malloc(len + 1);
    if (!data) return "Out of memory.";
    FILE *file = ec_host_open_read(path);
    if (!file) return "Cannot open the word list.";
    bool ok = fread(data, 1, len + 1, file) == len && !ferror(file);
    fclose(file);
    if (!ok) return "Cannot read the word list or its size changed.";
    if (memchr(data, 0, len) || !ec_utf8_valid(data, len)) return "Expected a UTF-8 word list without NULs.";
    data[len] = 0;
    char *p = data;
    if (len >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    size_t before = dict->count;
    while (*p) {
        char *word = p;
        p += strcspn(p, "\r\n");
        if (*p) *p++ = 0;
        word += strspn(word, " \t");
        size_t n = strlen(word);
        while (n && (word[n - 1] == ' ' || word[n - 1] == '\t')) word[--n] = 0;
        if (!n || *word == '#') continue;
        if (n >= 128) return "Word exceeds 127 UTF-8 bytes.";
        if (strpbrk(word, " \t")) return "Expected one word per line.";
        if (dict->count == dict->capacity) {
            if (dict->count == EC_SPELL_WORDS_MAX) return "Too many words in the combined lists.";
            size_t capacity = dict->capacity ? 2 * dict->capacity : 256;
            const char **words = realloc(dict->words, capacity * sizeof *words);
            if (!words) return "Out of memory.";
            dict->words = words;
            dict->capacity = capacity;
        }
        ec_spell_fold(word);
        dict->words[dict->count++] = word;
    }
    return dict->count == before ? "Empty word list." : NULL;
}

void ec_spell_dict_free(ec_spell_dict *dict) {
    if (!dict) return;
#ifdef _WIN32
    ec_spell_native_free(dict->native);
#endif
    free(dict->words);
    free(dict->data[0]);
    free(dict->data[1]);
    free(dict);
}

ec_spell_dict *ec_spell_dict_open(const ec_spell_options *options, char *error, size_t cap) {
    if (error && cap) *error = 0;
    ec_spell_dict *dict = calloc(1, sizeof *dict);
    const char *problem = NULL;
    if (!dict) problem = "Out of memory.";
    else if (!options) problem = "Missing spelling options.";
    if (problem) goto fail;
    for (int i = 0; i < 2; i++) {
        const char *s = options->language[i];
        if (!memchr(s, 0, sizeof options->language[i]) || !ec_utf8_valid(s, strlen(s))) {
            problem = "Invalid language tag or word list path.";
            goto fail;
        }
    }
    if (options->system) {
#ifdef _WIN32
        dict->native = ec_spell_native_open(options, error, cap);
        if (dict->native) return dict;
#else
        problem = "The system spell checker is only available on Windows.";
#endif
        goto fail;
    }
    for (int i = 0; i < 2; i++) {
        const char *path = options->language[i];
        if (!*path || (i && !strcmp(path, options->language[0]))) continue;
        problem = ec_spell_load(dict, i, path);
        if (problem) {
            if (error && cap) snprintf(error, cap, "Language %d: %s", i + 1, problem);
            ec_spell_dict_free(dict);
            return NULL;
        }
    }
    if (!dict->count) {
        problem = "Choose a word list.";
        goto fail;
    }
    qsort(dict->words, dict->count, sizeof *dict->words, ec_spell_compare);
    size_t unique = 1;
    for (size_t i = 1; i < dict->count; i++) {
        if (strcmp(dict->words[unique - 1], dict->words[i])) dict->words[unique++] = dict->words[i];
    }
    dict->count = unique;
    return dict;
fail:
    if (problem && error && cap) snprintf(error, cap, "%s", problem);
    ec_spell_dict_free(dict);
    return NULL;
}

static bool ec_spell_key(const char *word, char key[128]) {
    if (!word || !*word) return false;
    size_t n = 0;
    while (n < 128 && word[n]) n++;
    if (n == 128 || !ec_utf8_valid(word, n)) return false;
    memcpy(key, word, n + 1);
    ec_spell_fold(key);
    return true;
}

bool ec_spell_dict_has(ec_spell_dict *dict, const char *word) {
    char key[128];
    if (!dict || !ec_spell_key(word, key)) return false;
#ifdef _WIN32
    if (dict->native) return ec_spell_native_has(dict->native, word);
#endif
    const char *lookup = key;
    return bsearch(&lookup, dict->words, dict->count, sizeof *dict->words, ec_spell_compare) != NULL;
}

/* Levenshtein distance over Unicode scalars. Only the five diagonals within
 * two edits of the main diagonal can contribute to a suggestion. */
static int ec_spell_distance(const uint32_t *key, int n, const char *word) {
    int rows[2][129];
    int *prev = rows[0], *next = rows[1];
    size_t len = strlen(word);
    int i = 0;
    for (int j = 0; j <= 3; j++) prev[j] = j;
    for (size_t p = 0; p < len;) {
        uint32_t ch;
        p += (size_t)ec_utf8_decode(word, len, p, &ch);
        if (++i > n + 2) return 3;
        int first = i > 2 ? i - 2 : 1;
        int last = i + 2 < n ? i + 2 : n;
        next[first - 1] = first == 1 ? i : 3;
        next[last + 1] = 3;
        int best = 3;
        for (int j = first; j <= last; j++) {
            int cost = prev[j - 1] + (ch != key[j - 1]);
            if (prev[j] + 1 < cost) cost = prev[j] + 1;
            if (next[j - 1] + 1 < cost) cost = next[j - 1] + 1;
            next[j] = cost;
            if (cost < best) best = cost;
        }
        if (best > 2) return 3;
        int *swap = prev;
        prev = next;
        next = swap;
    }
    return i + 2 < n ? 3 : prev[n];
}

int ec_spell_dict_suggest(ec_spell_dict *dict, const char *word, char out[8][128]) {
    char key[128];
    if (!dict || !out || !ec_spell_key(word, key)) return 0;
#ifdef _WIN32
    if (dict->native) return ec_spell_native_suggest(dict->native, word, out);
#endif
    uint32_t chars[128];
    size_t len = strlen(key);
    int n = 0;
    for (size_t p = 0; p < len;) p += (size_t)ec_utf8_decode(key, len, p, &chars[n++]);

    /* The index is already in tie-break order. Keep at most eight per cost. */
    const char *hits[2][8];
    int count[2] = {0, 0};
    for (size_t i = 0; i < dict->count && count[0] < 8; i++) {
        int d = ec_spell_distance(chars, n, dict->words[i]);
        if (d >= 1 && d <= 2 && count[d - 1] < 8) hits[d - 1][count[d - 1]++] = dict->words[i];
    }
    int written = 0;
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < count[k] && written < 8; i++) strcpy(out[written++], hits[k][i]);
    }
    return written;
}
