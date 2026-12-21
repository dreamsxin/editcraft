/* Project data and its private, versioned INI format (see project_store.h). */
#include "app/project_store.h"
#include "app/filechanges.h"
#include "core/ec_doc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_PROJECT_HEADER "[EditCraft Projects]"

/* A timestamp can have coarse resolution. Keep the original bytes as well,
 * including their line endings, so even a same-size edit invalidates a save. */
struct ec_project_baseline {
    char path[EC_PATH_MAX];
    ec_filechange_sample sample;
    char *data;
    size_t len;
};

static bool ec_store_error(char *error, size_t cap, const char *reason) {
    if (error && cap) snprintf(error, cap, "%s", reason);
    return false;
}

static bool ec_field(const char *s, size_t cap, bool required) {
    size_t n = 0;
    bool nonblank = false;
    if (!s) return false;
    while (n < cap && s[n]) {
        unsigned char c = (unsigned char)s[n++];
        if (c < 32 || c == 127 || (c == 0xc2 && n < cap && (unsigned char)s[n] < 0xa0)) return false;
        if (c != ' ') nonblank = true;
    }
    return n < cap && (!required || nonblank) && ec_utf8_valid(s, n);
}

/* Compare stored names without consulting the filesystem. An item may be
 * relative to a different base or on a drive that is currently offline. */
static int ec_fold(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static bool ec_name_equal(const char *a, const char *b) {
    while (*a && ec_fold((unsigned char)*a) == ec_fold((unsigned char)*b)) { a++; b++; }
    return *a == *b;
}

static int ec_compare_paths(const char *a, const char *b) {
#ifdef _WIN32
    while (*a && *b) {
        int left = *a == '\\' ? '/' : ec_fold((unsigned char)*a);
        int right = *b == '\\' ? '/' : ec_fold((unsigned char)*b);
        if (left != right) return left - right;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
#else
    return strcmp(a, b);
#endif
}

static int ec_compare_keys(const void *a, const void *b) {
    return ec_compare_paths(*(const char *const *)a, *(const char *const *)b);
}

static bool ec_items_valid(const ec_project *p) {
    if (p->count < 0 || p->count > EC_PROJECT_ITEMS_MAX || (p->count && !p->items)) return false;
    for (int i = 0; i < p->count; i++) if (!ec_field(p->items[i].path, EC_PATH_MAX, true)) return false;
    if (p->count < 2) return true;
    const char **keys = malloc((size_t)p->count * sizeof *keys);
    if (!keys) return false;
    for (int i = 0; i < p->count; i++) keys[i] = p->items[i].path;
    qsort(keys, (size_t)p->count, sizeof *keys, ec_compare_keys);
    bool unique = true;
    for (int i = 1; i < p->count; i++) if (!ec_compare_paths(keys[i - 1], keys[i])) { unique = false; break; }
    free(keys);
    return unique;
}

static bool ec_book_valid(const ec_project_book *b) {
    if (!b->projects || b->count < 1 || b->count > EC_PROJECTS_MAX || b->active < 0 || b->active >= b->count ||
        !ec_field(b->description, sizeof b->description, false)) return false;
    for (int i = 0; i < b->count; i++) {
        const ec_project *p = &b->projects[i];
        if (!ec_field(p->name, sizeof p->name, true) || !ec_field(p->base, sizeof p->base, false) ||
            !ec_field(p->tag_category, sizeof p->tag_category, false) ||
            p->tool_group < -1 || p->tool_group > 9 || !ec_items_valid(p)) return false;
        for (int j = 0; j < i; j++) if (ec_name_equal(b->projects[j].name, p->name)) return false;
    }
    return true;
}

bool ec_project_item_add(ec_project *project, const char *path, bool dir) {
    ec_project_item item = { 0 };
    if (!project || project->count < 0 || project->count >= EC_PROJECT_ITEMS_MAX ||
        (project->count && !project->items) || !ec_field(path, sizeof item.path, true)) return false;
    for (int i = 0; i < project->count; i++) if (!ec_compare_paths(project->items[i].path, path)) return false;
    memcpy(item.path, path, strlen(path) + 1);
    item.dir = dir;
    ec_project_item *items = realloc(project->items, ((size_t)project->count + 1) * sizeof *items);
    if (!items) return false;
    project->items = items;
    items[project->count++] = item;
    return true;
}

static bool ec_copy_project(ec_project *dest, const ec_project *src) {
    if (src->count < 0 || src->count > EC_PROJECT_ITEMS_MAX || (src->count && !src->items)) return false;
    *dest = *src;
    dest->items = NULL;
    if (src->count) {
        size_t bytes = (size_t)src->count * sizeof *src->items;
        dest->items = malloc(bytes);
        if (!dest->items) return false;
        memcpy(dest->items, src->items, bytes);
    }
    return true;
}

bool ec_project_book_add(ec_project_book *book, const char *name, int copy_from) {
    ec_project next = { .tool_group = -1 };
    if (!book || book->count < 0 || book->count >= EC_PROJECTS_MAX || (book->count && !book->projects) ||
        copy_from < -1 || copy_from >= book->count || !ec_field(name, sizeof next.name, true)) return false;
    for (int i = 0; i < book->count; i++) if (ec_name_equal(book->projects[i].name, name)) return false;
    if (copy_from >= 0 && !ec_copy_project(&next, &book->projects[copy_from])) return false;
    memcpy(next.name, name, strlen(name) + 1);
    ec_project *projects = realloc(book->projects, ((size_t)book->count + 1) * sizeof *projects);
    if (!projects) { free(next.items); return false; }
    book->projects = projects;
    projects[book->count++] = next;
    return true;
}

void ec_project_book_free(ec_project_book *book) {
    if (!book) return;
    for (int i = 0; i < book->count; i++) free(book->projects[i].items);
    free(book->projects);
    if (book->baseline) free(book->baseline->data);
    free(book->baseline);
    *book = (ec_project_book){ 0 };
}

bool ec_project_book_clone(ec_project_book *dest, const ec_project_book *src) {
    if (!dest || !src || src->count < 0 || src->count > EC_PROJECTS_MAX || (src->count && !src->projects)) return false;
    if (dest == src) return true;
    ec_project_book copy = *src;
    copy.baseline = NULL;
    copy.count = 0;
    copy.projects = src->count ? calloc((size_t)src->count, sizeof *copy.projects) : NULL;
    if (src->count && !copy.projects) return false;
    for (int i = 0; i < src->count; i++) {
        if (!ec_copy_project(&copy.projects[i], &src->projects[i])) goto fail;
        copy.count++;
    }
    if (src->baseline) {
        copy.baseline = malloc(sizeof *copy.baseline);
        if (!copy.baseline) goto fail;
        *copy.baseline = *src->baseline;
        if (src->baseline->data) {
            copy.baseline->data = malloc(src->baseline->len + 1);
            if (!copy.baseline->data) goto fail;
            memcpy(copy.baseline->data, src->baseline->data, src->baseline->len + 1);
        }
    }
    ec_project_book_free(dest);
    *dest = copy;
    return true;
fail:
    ec_project_book_free(&copy);
    return false;
}

/* The parser consumes the whole file. Ignoring unknown fields or sections
 * would authorize a later save to silently discard them. */
static bool ec_ini_record(const char **cursor, const char *prefix, char *value, size_t cap) {
    const char *s = *cursor, *lf = strchr(s, '\n');
    size_t n = lf ? (size_t)(lf - s) : strlen(s), k = strlen(prefix);
    if (lf && n && s[n - 1] == '\r') n--;
    if (n < k || memcmp(s, prefix, k) != 0) return false;
    if (value) {
        if (n - k >= cap) return false;
        memcpy(value, s + k, n - k);
        value[n - k] = 0;
    } else if (n != k) return false;
    *cursor = lf ? lf + 1 : s + n;
    return true;
}

static bool ec_number(const char **cursor, const char *prefix, int min, int max, int *out) {
    char value[8];
    if (!ec_ini_record(cursor, prefix, value, sizeof value) || !*value) return false;
    if (min == -1 && strcmp(value, "-1") == 0) { *out = -1; return true; }
    int n = 0;
    for (const char *s = value; *s; s++) {
        if (*s < '0' || *s > '9') return false;
        n = n * 10 + (*s - '0');
        if (n > max) return false;
    }
    *out = n;
    return n >= min;
}

static bool ec_parse_book(ec_project_book *b, const char *s) {
    int count;
    if (!ec_ini_record(&s, EC_PROJECT_HEADER, NULL, 0)) return false;
    bool v2 = ec_ini_record(&s, "Version=2", NULL, 0);
    if ((!v2 && !ec_ini_record(&s, "Version=1", NULL, 0)) ||
        !ec_ini_record(&s, "Description=", b->description, sizeof b->description) ||
        !ec_number(&s, "Count=", 1, EC_PROJECTS_MAX, &count) ||
        !ec_number(&s, "Active=", 0, count - 1, &b->active)) return false;
    b->projects = calloc((size_t)count, sizeof *b->projects);
    if (!b->projects) return false;
    b->count = count;
    for (int i = 0; i < count; i++) {
        char key[32];
        int show, load;
        ec_project *p = &b->projects[i];
        snprintf(key, sizeof key, "[Project %d]", i);
        if (!ec_ini_record(&s, key, NULL, 0) || !ec_ini_record(&s, "Name=", p->name, sizeof p->name) ||
            !ec_ini_record(&s, "Base=", p->base, sizeof p->base) || !ec_number(&s, "ShowTitle=", 0, 1, &show) ||
            !ec_number(&s, "AutoLoad=", 0, 1, &load) || !ec_number(&s, "ToolGroup=", -1, 9, &p->tool_group) ||
            (v2 && !ec_ini_record(&s, "TagCategory=", p->tag_category, sizeof p->tag_category)) ||
            !ec_number(&s, "Items=", 0, EC_PROJECT_ITEMS_MAX, &p->count)) return false;
        p->show_title = show != 0;
        p->auto_load = load != 0;
        if (p->count) {
            p->items = calloc((size_t)p->count, sizeof *p->items);
            if (!p->items) return false;
        }
        for (int j = 0; j < p->count; j++) {
            ec_project_item *item = &p->items[j];
            item->dir = *s == 'D';
            snprintf(key, sizeof key, "%s%d=", item->dir ? "Dir" : "File", j);
            if (!ec_ini_record(&s, key, item->path, sizeof item->path)) return false;
        }
    }
    return !*s && ec_book_valid(b);
}

static bool ec_stamp_matches(const struct ec_project_baseline *base) {
    ec_filechange_sample now = ec_host_filechange_probe(base->path, false);
    return now.presence == EC_FILECHANGE_PRESENT && base->sample.presence == EC_FILECHANGE_PRESENT &&
           now.stamp.size == base->len && now.stamp.written == base->sample.stamp.written;
}

/* Read exactly the observed size. During save, compare in blocks without
 * allocating a third full copy of the file. */
static bool ec_read_snapshot(struct ec_project_baseline *base, bool compare) {
    FILE *file = ec_host_open_read(base->path);
    if (!file) return false;
    char block[8192];
    size_t pos = 0;
    while (pos < base->len) {
        size_t n = base->len - pos;
        if (n > sizeof block) n = sizeof block;
        if (fread(compare ? block : base->data + pos, 1, n, file) != n ||
            (compare && memcmp(block, base->data + pos, n) != 0)) break;
        pos += n;
    }
    bool ok = pos == base->len && fgetc(file) == EOF && !ferror(file);
    if (fclose(file) != 0) ok = false;
    return ok && ec_stamp_matches(base);
}

bool ec_project_book_load(ec_project_book *book, const char *path, bool create, char *error, size_t cap) {
    ec_project_book next = { 0 };
    const char *reason = "Could not read the project file. It may be busy or have changed.";
    if (error && cap) *error = 0;
    if (!book || !ec_field(path, sizeof next.path, true)) return ec_store_error(error, cap, "Invalid project file path.");
    struct ec_project_baseline *base = calloc(1, sizeof *base);
    if (!base) return ec_store_error(error, cap, "Not enough memory for the project file.");
    next.baseline = base;
    memcpy(next.path, path, strlen(path) + 1);
    memcpy(base->path, next.path, sizeof next.path);
    base->sample = ec_host_filechange_probe(path, false);
    if (base->sample.presence == EC_FILECHANGE_MISSING) {
        if (!create) { reason = "The project file does not exist."; goto fail; }
        if (!ec_project_book_add(&next, "Default", -1)) goto fail;
    } else {
        /* Upper bound from the field widths, including keys and CRLF. */
        const size_t limit = 512 + EC_PROJECTS_MAX * (EC_PATH_MAX + 384 + EC_PROJECT_ITEMS_MAX * (EC_PATH_MAX + 16));
        if (base->sample.presence != EC_FILECHANGE_PRESENT) goto fail;
        if (base->sample.stamp.size > limit) { reason = "The project file is too large."; goto fail; }
        base->len = (size_t)base->sample.stamp.size;
        base->data = malloc(base->len + 1);
        if (!base->data || !ec_read_snapshot(base, false)) goto fail;
        base->data[base->len] = 0;
        if (memchr(base->data, 0, base->len) || !ec_parse_book(&next, base->data)) {
            reason = "Expected an EditCraft Projects version 1 or 2 file. The format is invalid or unsupported.";
            goto fail;
        }
    }
    ec_project_book_free(book);
    *book = next;
    return true;
fail:
    ec_project_book_free(&next);
    return ec_store_error(error, cap, reason);
}

static bool ec_append(char *data, size_t cap, size_t *len, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(data + *len, cap - *len, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= cap - *len) return false;
    *len += (size_t)n;
    return true;
}

static char *ec_encode_book(const ec_project_book *b, size_t *len) {
    size_t cap = 512;
    bool v2 = false;
    for (int i = 0; i < b->count; i++) {
        const ec_project *p = &b->projects[i];
        if (*p->tag_category) v2 = true;
        cap += 128 + strlen(p->name) + strlen(p->base) + strlen(p->tag_category);
        for (int j = 0; j < p->count; j++) cap += 16 + strlen(p->items[j].path);
    }
    char *data = malloc(cap);
    *len = 0;
    if (!data) return NULL;
    bool ok = ec_append(data, cap, len, EC_PROJECT_HEADER "\nVersion=%d\nDescription=%s\nCount=%d\nActive=%d\n",
                        v2 ? 2 : 1, b->description, b->count, b->active);
    for (int i = 0; ok && i < b->count; i++) {
        const ec_project *p = &b->projects[i];
        ok = ec_append(data, cap, len, "[Project %d]\nName=%s\nBase=%s\nShowTitle=%d\nAutoLoad=%d\nToolGroup=%d\n",
                       i, p->name, p->base, p->show_title, p->auto_load, p->tool_group);
        if (ok && v2) ok = ec_append(data, cap, len, "TagCategory=%s\n", p->tag_category);
        if (ok) ok = ec_append(data, cap, len, "Items=%d\n", p->count);
        for (int j = 0; ok && j < p->count; j++) {
            const ec_project_item *item = &p->items[j];
            ok = ec_append(data, cap, len, "%s%d=%s\n", item->dir ? "Dir" : "File", j, item->path);
        }
    }
    if (!ok) { free(data); return NULL; }
    return data;
}

bool ec_project_book_save(ec_project_book *book, char *error, size_t cap) {
    static const char suffix[] = ".editcraft.tmp";
    char temp[EC_PATH_MAX + sizeof suffix];
    size_t len;
    if (error && cap) *error = 0;
    if (!book || !book->baseline || !ec_field(book->path, sizeof book->path, true) ||
        strcmp(book->path, book->baseline->path) != 0 || !ec_book_valid(book))
        return ec_store_error(error, cap, "Invalid project data or project file path.");
    struct ec_project_baseline *base = book->baseline;
    char *data = ec_encode_book(book, &len);
    if (!data) return ec_store_error(error, cap, "Could not encode the project file.");
    snprintf(temp, sizeof temp, "%s%s", book->path, suffix);
    bool replace = base->data != NULL;
    if (replace ? !ec_stamp_matches(base) || !ec_read_snapshot(base, true) :
                  ec_host_filechange_probe(book->path, false).presence != EC_FILECHANGE_MISSING) {
        free(data);
        return ec_store_error(error, cap, "The project file changed, disappeared or is inaccessible. Reopen it before saving.");
    }
    if (!ec_host_publish(book->path, temp, data, len, replace)) {
        free(data);
        return ec_store_error(error, cap, "Could not publish the project file. Check the destination and permissions.");
    }
    free(base->data);
    base->data = data;
    base->len = len;
    base->sample = ec_host_filechange_probe(book->path, false);
    return true;
}
