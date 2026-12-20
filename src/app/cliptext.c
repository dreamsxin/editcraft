#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CLIP_NONE, CLIP_LOAD, CLIP_RELOAD, CLIP_BROWSE, CLIP_EDIT, CLIP_INSERT, CLIP_INSERT_NEW,
    CLIP_SWITCH, CLIP_REMOVE, CLIP_CREATE, CLIP_SAVE, CLIP_ADD_ITEM, CLIP_EDIT_ITEM,
    CLIP_REMOVE_ITEM, CLIP_SORT, CLIP_APPLY_ITEM, CLIP_DELETE_ITEM, CLIP_MOVE, CLIP_DROP,
    CLIP_FLOAT, CLIP_LOCATION, CLIP_ADD_SELECTION
};

enum { CLIP_EXAMPLES = -1 };

typedef struct ec_clip_span {
    size_t start, name_end, body, body_end, end;
} ec_clip_span;

typedef struct ec_clip_source {
    size_t sort, header_end;
    bool sorted;
    ec_clip_span item;
} ec_clip_source;

static bool ec_cliptext_matches(const char *text, ec_clip_span span, const ec_clip_entry *entry) {
    size_t begin = span.body_end > span.body ? span.body : span.start + 3;
    size_t end = span.body_end > span.body ? span.body_end : span.name_end;
    return strlen(entry->name) == span.name_end - span.start - 3 &&
           memcmp(text + span.start + 3, entry->name, span.name_end - span.start - 3) == 0 &&
           strlen(entry->body) == end - begin && memcmp(text + begin, entry->body, end - begin) == 0;
}

/* The core parser owns validation and expansion. Locate source spans for
 * editing without reserializing headers, comments, or other entries. */
static ec_clip_source ec_cliptext_source(const char *text, size_t len, int index, const ec_clip_entry *match) {
    ec_clip_source result = { .sort = SIZE_MAX, .header_end = len, .item = { .start = SIZE_MAX } };
    ec_clip_span item = { .start = SIZE_MAX };
    bool header = true;
    int row = 0;
    for (size_t next = 0; ; ) {
        size_t start = next, end = start;
        while (end < len && text[end] != '\r' && text[end] != '\n') end++;
        int term;
        ec_eol_at(text, len, end, &term);
        next = end + (size_t)term;
        bool entry = end - start >= 3 && memcmp(text + start, "#T=", 3) == 0;
        bool delimiter = end - start == 1 && text[start] == '#';
        if (entry || delimiter || start == len) {
            if (header) { result.header_end = start; header = false; }
            if (item.start != SIZE_MAX) {
                item.end = start;
                if (result.item.start == SIZE_MAX && (match ? ec_cliptext_matches(text, item, match) : row == index))
                    result.item = item;
                row++;
            }
            if (start == len) break;
            item = (ec_clip_span){ entry ? start : SIZE_MAX, end, next, next, next };
        } else if (item.start != SIZE_MAX) {
            item.body_end = end;
        } else if (header && start && end - start == 7 && memcmp(text + start, "#SORT=", 6) == 0) {
            result.sort = start + 6;
            result.sorted = text[result.sort] == 'y' || text[result.sort] == 'Y';
        }
    }
    return result;
}

/* Registered paths are persisted as single lines in session.ini. */
static bool ec_cliptext_path_valid(const char *path) {
    if (!path || !*path || strlen(path) >= EC_PATH_MAX || strpbrk(path, "\r\n")) return false;
#ifdef _WIN32
    return path[0] == '/' || path[0] == '\\' || (path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
#else
    return path[0] == '/';
#endif
}

static int ec_cliptext_find(const ec_cliptext *clips, const char *path) {
    for (int i = 0; i < clips->count; i++) {
        if (strcmp(clips->libraries[i], path) == 0) return i;
    }
    return -1;
}

bool ec_cliptext_register(ec_cliptext *clips, const char *path) {
    if (!ec_cliptext_path_valid(path)) return false;
    if (ec_cliptext_find(clips, path) >= 0) return true;
    if (clips->count == EC_CLIPTEXT_MAX_LIBRARIES) return false;
    snprintf(clips->libraries[clips->count++], EC_PATH_MAX, "%s", path);
    return true;
}

static char *ec_cliptext_examples(void) {
    char *exe = ec_host_exe_dir();
    char *path = exe ? ec_path_join(exe, "assets/cliptext/examples.ctl") : NULL;
    char *full = path ? ec_host_full_path(path) : NULL;
    free(path);
    free(exe);
    return full;
}

static void ec_cliptext_reset_drag(ec_cliptext *clips) {
    clips->drag_kind = EC_CLIP_DRAG_NONE;
    clips->dragging = clips->drag_released = false;
}

static bool ec_cliptext_load(ec_cliptext *clips, const char *path) {
    if (!ec_cliptext_path_valid(path)) {
        snprintf(clips->error, sizeof clips->error, "Could not resolve the library path.");
        return false;
    }
    ec_doc doc;
    char error[96];
    ec_host_stamp before;
    bool stamped = ec_host_file_stamp(path, &before);
    ec_doc_init(&doc);
    bool ok = ec_doc_load(&doc, path, error, sizeof error);
    if (ok) {
        char *text = ec_doc_slice(&doc, 0, doc.len);
        ok = text && ec_clip_library_parse(&clips->library, text, doc.len);
        if (ok) clips->sorted = ec_cliptext_source(text, doc.len, -1, NULL).sorted;
        free(text);
        if (!ok) snprintf(error, sizeof error, "Expected a .ctl library starting with #TITLE=.");
    }
    ec_doc_free(&doc);
    if (!ok) {
        snprintf(clips->error, sizeof clips->error, "%s", error);
        return false;
    }
    snprintf(clips->path, sizeof clips->path, "%s", path);
    snprintf(clips->loaded_path, sizeof clips->loaded_path, "%s", path);
    ec_row_list_reset(&clips->list);
    if (clips->library.count) clips->list.selected = 0;
    clips->has_stamp = stamped && ec_host_file_stamp(path, &clips->stamp) &&
                       before.written == clips->stamp.written && before.size == clips->stamp.size;
    ec_cliptext_reset_drag(clips);
    clips->reset_scroll = true;
    clips->error[0] = 0;
    return true;
}

void ec_cliptext_free(ec_cliptext *clips) {
    free(clips->title);
    free(clips->body);
    ec_clip_library_free(&clips->library);
}

static bool ec_cliptext_switch(ec_cliptext *clips, int index) {
    if (index < CLIP_EXAMPLES || index >= clips->count) return false;
    char *examples = index == CLIP_EXAMPLES ? ec_cliptext_examples() : NULL;
    const char *path = index == CLIP_EXAMPLES ? examples : clips->libraries[index];
    bool loaded = ec_cliptext_load(clips, path);
    free(examples);
    if (loaded) clips->active = clips->switch_to = index;
    return loaded;
}

static char *ec_cliptext_resolve(const ec_app *a, const char *path) {
    if (!*path) return NULL;
    char *full = ec_host_full_path(path);
    if (ec_cliptext_path_valid(path)
#ifdef _WIN32
        || path[1] == ':'
#endif
    ) return full;
    /* Keep the working directory first for existing relative paths. */
    ec_host_stamp stamp;
    if (full && ec_host_file_stamp(full, &stamp)) return full;
    char *asset = ec_directories_find_asset(ec_directories_syntax(&a->directories), path);
    if (!asset) return full;
    char *resolved = ec_host_full_path(asset);
    free(asset);
    if (!resolved) return full;
    free(full);
    return resolved;
}

static void ec_cliptext_open_library(ec_app *a, const char *path) {
    ec_cliptext *clips = &a->cliptext;
    char *full = ec_cliptext_resolve(a, path);
    if (!ec_cliptext_path_valid(full)) {
        snprintf(clips->error, sizeof clips->error, "Could not resolve the library path.");
        free(full);
        return;
    }
    int index = ec_cliptext_find(clips, full);
    char *examples = ec_cliptext_examples();
    if (examples && strcmp(examples, full) == 0) {
        ec_cliptext_switch(clips, CLIP_EXAMPLES);
    } else if (index >= 0) {
        ec_cliptext_switch(clips, index);
    } else if (clips->count == EC_CLIPTEXT_MAX_LIBRARIES) {
        snprintf(clips->error, sizeof clips->error, "Remove a library before adding another.");
    } else if (ec_cliptext_load(clips, full) && ec_cliptext_register(clips, full)) {
        clips->active = clips->switch_to = clips->count - 1;
    }
    free(examples);
    free(full);
}

static bool ec_cliptext_item(const ec_cliptext *clips, int row) {
    return row >= 0 && (size_t)row < clips->library.count;
}

static int ec_cliptext_document(const ec_app *a) {
    const char *path = a->cliptext.loaded_path;
    for (int i = 0; i < a->count; i++) {
        const char *open = a->docs[i].doc.path;
        if (open && strcmp(path, open) == 0) return i;
    }
    return -1;
}

static bool ec_cliptext_same_file(const ec_cliptext *clips) {
    ec_host_stamp stamp;
    return clips->has_stamp && ec_host_file_stamp(clips->loaded_path, &stamp) &&
           stamp.written == clips->stamp.written && stamp.size == clips->stamp.size;
}

static bool ec_cliptext_publish(const char *path, const char *text, size_t len, ec_doc *doc) {
    char temporary[EC_PATH_MAX + 32];
    snprintf(temporary, sizeof temporary, "%s.editcraft-clip.tmp", path);
    if (!doc || doc->enc == EC_ENC_UTF8) return ec_host_publish(path, temporary, text, len, doc != NULL);
    /* Reserve the stage exclusively before using the document's encoding writer. */
    char claim[EC_PATH_MAX + 40];
    snprintf(claim, sizeof claim, "%s.claim", temporary);
    if (!ec_host_publish(temporary, claim, "", 0, false)) return false;
    char error[120];
    bool saved = ec_doc_save_copy(doc, text, len, temporary, error, sizeof error) && ec_host_replace(temporary, path);
    if (!saved) ec_host_remove(temporary);
    return saved;
}

static void ec_cliptext_create(ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    char path[EC_PATH_MAX] = "", contents[EC_PATH_MAX + 12];
    if (clips->count == EC_CLIPTEXT_MAX_LIBRARIES || !a->pick_file || !a->pick_file(a, true, path, sizeof path) || !path[0]) return;
    const char *name = ec_path_name(path);
    size_t len = strlen(name), path_len = strlen(path);
    if (len > 4 && name[len - 4] == '.' && (name[len - 3] == 'c' || name[len - 3] == 'C') &&
        (name[len - 2] == 't' || name[len - 2] == 'T') && (name[len - 1] == 'l' || name[len - 1] == 'L')) {
        len -= 4;
    } else if (path_len + sizeof ".ctl" <= sizeof path) {
        memcpy(path + path_len, ".ctl", sizeof ".ctl");
    } else {
        snprintf(clips->error, sizeof clips->error, "The library path is too long for the .ctl suffix.");
        return;
    }
    char *full = ec_host_full_path(path);
    int n = snprintf(contents, sizeof contents, "#TITLE=%.*s\r\n", (int)len, name);
    if (ec_cliptext_path_valid(full) && n > 0 && (size_t)n < sizeof contents &&
        ec_cliptext_publish(full, contents, (size_t)n, NULL)) {
        ec_cliptext_open_library(a, full);
    } else {
        snprintf(clips->error, sizeof clips->error, "Could not create the library. Choose a new file name in a writable folder.");
    }
    free(full);
}

static bool ec_cliptext_read_source(ec_app *a, ec_doc *doc, char **text) {
    ec_cliptext *clips = &a->cliptext;
    if (clips->active < 0 || !clips->loaded_path[0]) return false;
    int open = ec_cliptext_document(a);
    if (open >= 0 && a->docs[open].doc.modified) {
        snprintf(clips->error, sizeof clips->error, "Save the changes in the library editor before editing the clip list.");
        return false;
    }
    if (!ec_cliptext_same_file(clips)) {
        snprintf(clips->error, sizeof clips->error, "The library file changed. Use Reload before editing the list.");
        return false;
    }
    if (!ec_doc_load(doc, clips->loaded_path, clips->error, sizeof clips->error)) return false;
    *text = ec_doc_slice(doc, 0, doc->len);
    if (*text) return true;
    snprintf(clips->error, sizeof clips->error, "Could not read the library contents.");
    return false;
}

static ec_clip_source ec_cliptext_source_row(const ec_cliptext *clips, const ec_doc *doc, const char *text, int row) {
    const ec_clip_entry *entry = ec_cliptext_item(clips, row) ? &clips->library.entries[row] : NULL;
    ec_clip_source source = ec_cliptext_source(text, doc->len, row, clips->sorted ? entry : NULL);
    if (entry && source.item.start != SIZE_MAX && !ec_cliptext_matches(text, source.item, entry))
        source.item.start = SIZE_MAX;
    return source;
}

static bool ec_cliptext_draft(char **draft, size_t *cap, const char *text, size_t len, size_t extra) {
    if (len > SIZE_MAX - extra) return false;
    if (len + extra > *cap) {
        char *buffer = realloc(*draft, len + extra);
        if (!buffer) return false;
        *draft = buffer;
        *cap = len + extra;
    }
    memcpy(*draft, text, len);
    (*draft)[len] = 0;
    return true;
}

static void ec_cliptext_open_item(ec_app *a, int action, const char *body, size_t len) {
    ec_cliptext *clips = &a->cliptext;
    ec_doc doc;
    char *text = NULL;
    bool ready = false;
    int row = clips->list.selected;
    ec_doc_init(&doc);
    if (ec_cliptext_read_source(a, &doc, &text)) {
        if (action == CLIP_ADD_ITEM) {
            ready = ec_cliptext_draft(&clips->title, &clips->title_cap, "", 0, EC_CLIPTEXT_TITLE_MAX) &&
                    ec_cliptext_draft(&clips->body, &clips->body_cap, body, len, EC_CLIPTEXT_BODY_MAX);
        } else if (ec_cliptext_item(clips, row)) {
            ec_clip_span span = ec_cliptext_source_row(clips, &doc, text, row).item;
            size_t body_len = span.body_end - span.body;
            const char *name = clips->library.entries[row].name;
            ready = span.start != SIZE_MAX &&
                    ec_cliptext_draft(&clips->title, &clips->title_cap, name, strlen(name), EC_CLIPTEXT_TITLE_MAX) &&
                    (action == CLIP_REMOVE_ITEM || ec_cliptext_draft(&clips->body, &clips->body_cap, text + span.body, body_len, EC_CLIPTEXT_BODY_MAX));
        }
    }
    free(text);
    ec_doc_free(&doc);
    if (ready) {
        clips->error[0] = 0;
        clips->edit_row = action == CLIP_ADD_ITEM ? -1 : row;
        clips->dialog = action;
        clips->dialog_id++;
    }
}

static bool ec_cliptext_write_item(ec_doc *doc, const ec_cliptext *clips, ec_clip_span span) {
    const size_t title_len = strlen(clips->title), body_len = strlen(clips->body);
    if (title_len > SIZE_MAX - 8 || body_len > (SIZE_MAX - title_len - 8) / 3) return false;
    size_t capacity = title_len + body_len * 3 + 8;
    char *entry = malloc(capacity);
    if (!entry) return false;
    const char *eol = ec_eol_bytes(doc->eol);
    size_t eol_len = ec_eol_len(doc->eol), length = 0;
    bool append = clips->edit_row < 0;
    size_t position = append ? doc->len : span.start;
    if (append && position && ec_doc_char(doc, position - 1) != '\r' && ec_doc_char(doc, position - 1) != '\n') {
        memcpy(entry, eol, eol_len);
        length += eol_len;
    }
    int header = snprintf(entry + length, capacity - length, "#T=%s%s", clips->title, eol);
    if (header < 0 || (size_t)header >= capacity - length) { free(entry); return false; }
    length += (size_t)header;
    const char *body = clips->body;
    for (size_t pos = 0; pos < body_len; ) {
        size_t end = pos;
        while (end < body_len && body[end] != '\r' && body[end] != '\n') end++;
        if ((end - pos == 1 && body[pos] == '#') || (end - pos >= 3 && memcmp(body + pos, "#T=", 3) == 0))
            entry[length++] = '^';
        memcpy(entry + length, body + pos, end - pos);
        length += end - pos;
        memcpy(entry + length, eol, eol_len);
        length += eol_len;
        int term;
        ec_eol_at(body, body_len, end, &term);
        pos = end + (size_t)term;
        if (term && pos == body_len) {
            memcpy(entry + length, eol, eol_len);   /* includes the body's final line break */
            length += eol_len;
        }
    }
    bool ok = ec_doc_replace(doc, position, append ? 0 : span.end - span.start, entry, length);
    free(entry);
    return ok;
}

static bool ec_cliptext_move_item(ec_doc *doc, const char *text, ec_clip_span from, ec_clip_span to) {
    size_t dest = to.start < from.start ? to.start : to.end;
    const char *eol = ec_eol_bytes(doc->eol);
    size_t length = from.end - from.start, eol_len = ec_eol_len(doc->eol);
    bool split = dest && text[dest - 1] != '\r' && text[dest - 1] != '\n';
    bool finish = dest < doc->len && from.end == doc->len && text[doc->len - 1] != '\r' && text[doc->len - 1] != '\n';
    if (length > SIZE_MAX - eol_len * 2) return false;
    char *bytes = malloc(length + eol_len * 2);
    if (!bytes) return false;
    size_t prefix = split ? eol_len : 0;
    if (prefix) memcpy(bytes, eol, prefix);
    memcpy(bytes + prefix, text + from.start, length);
    if (finish) memcpy(bytes + prefix + length, eol, eol_len);
    bool ok = ec_doc_delete(doc, from.start, length);
    if (ok) ok = ec_doc_insert(doc, dest > from.start ? dest - length : dest, bytes,
                                prefix + length + (finish ? eol_len : 0));
    free(bytes);
    return ok;
}

static void ec_cliptext_change(ec_app *a, int action) {
    ec_cliptext *clips = &a->cliptext;
    ec_doc doc;
    ec_clip_library parsed = {0};
    char *text = NULL, *updated = NULL;
    bool changed = false;
    int row = action == CLIP_MOVE ? clips->drag_row : clips->edit_row;
    ec_doc_init(&doc);
    if (!ec_cliptext_read_source(a, &doc, &text)) goto end;
    ec_clip_source source = ec_cliptext_source_row(clips, &doc, text, row);
    clips->error[0] = 0;
    if (action == CLIP_SORT) {
        const char *value = clips->sorted ? "n" : "y";
        if (source.sort != SIZE_MAX) changed = ec_doc_replace(&doc, source.sort, 1, value, 1);
        else {
            const char *eol = ec_eol_bytes(doc.eol);
            bool split = source.header_end && text[source.header_end - 1] != '\r' && text[source.header_end - 1] != '\n';
            char control[16];
            int n = snprintf(control, sizeof control, "%s#SORT=%s%s", split ? eol : "", value, eol);
            if (n > 0 && (size_t)n < sizeof control) changed = ec_doc_insert(&doc, source.header_end, control, (size_t)n);
        }
        row = clips->list.selected;
    } else if (action == CLIP_APPLY_ITEM && (row < 0 || source.item.start != SIZE_MAX)) {
        changed = ec_cliptext_write_item(&doc, clips, source.item);
        if (row < 0) row = (int)clips->library.count;
    } else if (source.item.start != SIZE_MAX && action == CLIP_DELETE_ITEM) {
        changed = ec_doc_delete(&doc, source.item.start, source.item.end - source.item.start);
    } else if (source.item.start != SIZE_MAX && action == CLIP_MOVE && !clips->sorted) {
        ec_clip_span to = ec_cliptext_source_row(clips, &doc, text, clips->move_to).item;
        if (to.start != SIZE_MAX && to.start != source.item.start) {
            changed = ec_cliptext_move_item(&doc, text, source.item, to);
            row = clips->move_to;
        }
    }
    if (changed) updated = ec_doc_slice(&doc, 0, doc.len);
    if (!updated || !ec_clip_library_parse(&parsed, updated, doc.len) || !ec_cliptext_same_file(clips) ||
        !ec_cliptext_publish(clips->loaded_path, updated, doc.len, &doc)) {
        snprintf(clips->error, sizeof clips->error, "Could not save this clip change. Check file permissions or Reload the library.");
        goto end;
    }
    if (action == CLIP_SORT && ec_cliptext_item(clips, row)) {
        const ec_clip_entry *selected = &clips->library.entries[row];
        for (size_t i = 0; i < parsed.count; i++) {
            if (strcmp(parsed.entries[i].name, selected->name) == 0 && strcmp(parsed.entries[i].body, selected->body) == 0) {
                row = (int)i;
                break;
            }
        }
    }
    ec_clip_library_free(&clips->library);
    clips->library = parsed;
    parsed = (ec_clip_library){0};
    clips->sorted = ec_cliptext_source(updated, doc.len, -1, NULL).sorted;
    clips->has_stamp = ec_host_file_stamp(clips->loaded_path, &clips->stamp);
    if (action == CLIP_APPLY_ITEM && clips->sorted)
        for (size_t i = 0; i < clips->library.count; i++)
            if (strcmp(clips->library.entries[i].name, clips->title) == 0) { row = (int)i; break; }
    ec_row_list_reset(&clips->list);
    if (clips->library.count) {
        clips->list.selected = (size_t)row < clips->library.count ? row : (int)clips->library.count - 1;
        clips->list.scroll = true;
    }
    int open = ec_cliptext_document(a);
    if (open >= 0) ec_reload_file(a, open, doc.enc);
    clips->dialog = 0;
end:
    free(updated);
    free(text);
    ec_clip_library_free(&parsed);
    ec_doc_free(&doc);
}

static bool ec_cliptext_selection_matches(const ec_document *doc, const ec_cliptext *clips) {
    if (doc->serial != clips->drag_serial || doc->doc.edit_seq != clips->drag_edit_seq) return false;
    size_t first, last;
    int left, right;
    if (ec_view_column_mode(&doc->view) == EC_COLUMN_SELECTED) {
        return ec_view_column_range(&doc->view, &first, &left, &last, &right) &&
               first == clips->drag_first && last == clips->drag_last &&
               left == clips->drag_left && right == clips->drag_right;
    }
    ec_view_sel(&doc->view, &first, &last);
    return clips->drag_left == clips->drag_right && first == clips->drag_first && last == clips->drag_last;
}

static void ec_cliptext_open_selection(ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    if (!ec_cliptext_selection_current(a)) return;
    ec_document *doc = &a->docs[a->active];
    size_t len = clips->drag_last - clips->drag_first;
    char *body = clips->drag_left < clips->drag_right ? ec_view_column_text(&doc->view, &len) :
                 ec_doc_slice(&doc->doc, clips->drag_first, clips->drag_last);
    if (body && len && !memchr(body, 0, len)) ec_cliptext_open_item(a, CLIP_ADD_ITEM, body, len);
    else ec_app_statusf(a, "Could not copy the selected text into a clip.");
    free(body);
}

const ec_clip_library *ec_cliptext_current(ec_cliptext *clips) {
    if (!clips->initialized) {
        clips->active = clips->switch_to = CLIP_EXAMPLES;
        int saved = ec_cliptext_find(clips, clips->restore_path);
        if (!ec_cliptext_switch(clips, saved) && saved != CLIP_EXAMPLES) {
            ec_cliptext_switch(clips, CLIP_EXAMPLES);
            if (clips->library.title)
                snprintf(clips->error, sizeof clips->error, "Could not restore the previous library.");
        }
        clips->initialized = true;
    }
    return &clips->library;
}

void ec_cliptext_pending(ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    int action = clips->action;
    int drag_row = clips->drag_row;
    clips->action = CLIP_NONE;
    if (clips->drag_released || (clips->drag_kind == EC_CLIP_DRAG_SELECTION && !ec_cliptext_selection_current(a)))
        ec_cliptext_reset_drag(clips);
    if (!a->side.show || a->side.page != EC_SIDE_CLIPTEXT) {
        ec_cliptext_reset_drag(clips);
        clips->dialog = 0;
        return;
    }
    ec_cliptext_current(clips);
    switch (action) {
    case CLIP_LOAD:
        ec_cliptext_open_library(a, clips->path);
        break;
    case CLIP_BROWSE: {
        char path[EC_PATH_MAX] = "";
        if (a->pick_file && a->pick_file(a, false, path, sizeof path) && path[0]) ec_cliptext_open_library(a, path);
        break;
    }
    case CLIP_RELOAD:
        ec_cliptext_switch(clips, clips->active);
        break;
    case CLIP_CREATE:
        ec_cliptext_create(a);
        break;
    case CLIP_SAVE: {
        int index = ec_cliptext_document(a);
        if (index >= 0 && a->docs[index].doc.modified && !ec_app_save(a, index)) break;
        if (clips->loaded_path[0] && ec_cliptext_switch(clips, clips->active)) ec_app_statusf(a, "Cliptext library saved.");
        break;
    }
    case CLIP_ADD_ITEM: case CLIP_EDIT_ITEM: case CLIP_REMOVE_ITEM:
        ec_cliptext_open_item(a, action, "", 0);
        break;
    case CLIP_ADD_SELECTION:
        if (clips->active >= 0 && !clips->dialog && a->ask == EC_ASK_NONE) ec_cliptext_open_selection(a);
        break;
    case CLIP_APPLY_ITEM: case CLIP_DELETE_ITEM: case CLIP_SORT: case CLIP_MOVE:
        ec_cliptext_change(a, action);
        break;
    case CLIP_FLOAT:
        a->side_floating = !a->side_floating;
        break;
    case CLIP_LOCATION:
        ec_preferences_open_layout(a);
        break;
    case CLIP_SWITCH:
        ec_cliptext_switch(clips, clips->switch_to);
        break;
    case CLIP_REMOVE: {
        int index = clips->switch_to;
        if (index < 0 || index >= clips->count) break;
        if (index == clips->active && !ec_cliptext_switch(clips, CLIP_EXAMPLES)) {
            ec_clip_library_free(&clips->library);
            ec_row_list_reset(&clips->list);
            clips->active = CLIP_EXAMPLES;
            clips->path[0] = clips->loaded_path[0] = 0;
        }
        memmove(&clips->libraries[index], &clips->libraries[index + 1],
                (size_t)(clips->count - index - 1) * sizeof clips->libraries[0]);
        clips->count--;
        if (clips->active > index) clips->active--;
        clips->switch_to = clips->active;
        if (clips->library.title) clips->error[0] = 0;
        break;
    }
    case CLIP_EDIT:
        if (clips->loaded_path[0] && ec_app_open(a, clips->loaded_path)) {
            clips->list.owner = 0;
            a->editor_focus_request = true;
        }
        break;
    case CLIP_INSERT: case CLIP_INSERT_NEW: case CLIP_DROP: {
        int row = action == CLIP_DROP ? drag_row : clips->list.selected;
        if (!ec_cliptext_item(clips, row)) break;
        int tab = action == CLIP_INSERT_NEW ? ec_app_new(a) : a->active;
        ec_document *document = tab >= 0 ? &a->docs[tab] : NULL;
        if (action == CLIP_DROP) {
            if (!document || document->serial != clips->drop_serial || document->doc.edit_seq != clips->drop_edit_seq) break;
            ec_view *v = &document->view;
            ec_column_mode mode = ec_view_column_mode(v);
            if (!document->doc.read_only && mode != EC_COLUMN_TRACK && mode != EC_COLUMN_SELECTED && !ec_view_has_sel(v))
                ec_view_move_to_row(v, clips->drop_line, clips->drop_row, clips->drop_cell, false);
        }
        if (!document || !ec_view_insert_clip(&document->view, clips->library.entries[row].body, ec_app_datetime(a, EC_DT_DATE))) {   /* ^@: the Date command's format */
            ec_app_statusf(a, "Cannot insert this clip. Use a writable document and a regular selection.");
            break;
        }
        clips->list.owner = 0;
        a->editor_focus_request = true;
        break;
    }
    default: break;
    }
}

bool ec_cliptext_drag_active(cui_ctx *ui, const ec_app *a) {
    const ec_cliptext *clips = &a->cliptext;
    if (clips->drag_kind == EC_CLIP_DRAG_NONE || !a->side.show || a->side.page != EC_SIDE_CLIPTEXT ||
        clips->dialog || !cui_window_focused(ui) || cui_key_pressed(ui, CUI_KEY_ESCAPE)) return false;
    cui_vec2 mouse = cui_mouse_pos(ui);
    float dx = mouse.x - clips->drag_start.x, dy = mouse.y - clips->drag_start.y;
    return clips->dragging || dx * dx + dy * dy >= 25;
}

bool ec_cliptext_selection_arm(cui_ctx *ui, ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    if (!a->side.show || a->side.page != EC_SIDE_CLIPTEXT || clips->dialog ||
        clips->drag_kind != EC_CLIP_DRAG_NONE || !cui_mouse_down(ui, CUI_MOUSE_LEFT)) return false;
    const ec_document *doc = &a->docs[a->active];
    clips->drag_left = clips->drag_right = 0;
    if (ec_view_column_mode(&doc->view) == EC_COLUMN_SELECTED) {
        if (!ec_view_column_range(&doc->view, &clips->drag_first, &clips->drag_left,
                                  &clips->drag_last, &clips->drag_right)) return false;
    } else ec_view_sel(&doc->view, &clips->drag_first, &clips->drag_last);
    clips->drag_serial = doc->serial;
    clips->drag_edit_seq = doc->doc.edit_seq;
    clips->drag_start = cui_mouse_pos(ui);
    clips->drag_kind = EC_CLIP_DRAG_SELECTION;
    return true;
}

bool ec_cliptext_selection_current(const ec_app *a) {
    return a->active >= 0 && ec_cliptext_selection_matches(&a->docs[a->active], &a->cliptext);
}

void ec_cliptext_drop(ec_app *a, uint64_t serial, uint64_t edit_seq, size_t line, size_t row, int cell) {
    ec_cliptext *clips = &a->cliptext;
    if (clips->action != CLIP_NONE || clips->drag_kind != EC_CLIP_DRAG_ITEM) return;
    clips->drop_serial = serial;
    clips->drop_edit_seq = edit_seq;
    clips->drop_line = line;
    clips->drop_row = row;
    clips->drop_cell = cell;
    clips->drag_released = true;
    clips->action = CLIP_DROP;
}

void ec_cliptext_focus(ec_app *a) {
    if (a->cliptext.list.selected >= 0) a->cliptext.list.focus = a->cliptext.list.scroll = true;
}

void ec_cliptext_key(ec_app *a, int key) {
    ec_cliptext *clips = &a->cliptext;
    if (key == CUI_KEY_ENTER) clips->action = CLIP_INSERT;
    else if (key == CUI_KEY_ESCAPE) {
        clips->list.owner = 0;
        a->editor_focus_request = true;
    } else if (key == CUI_KEY_UP || key == CUI_KEY_DOWN) {
        int row = clips->list.selected + (key == CUI_KEY_UP ? -1 : 1);
        if (row >= 0 && (size_t)row < clips->library.count) {
            clips->list.selected = row;
            ec_cliptext_focus(a);
        }
    }
}

static void ec_cliptext_list_menu(cui_ctx *ui, ec_app *a, int row) {
    ec_cliptext *clips = &a->cliptext;
    bool selected = ec_cliptext_item(clips, row), writable = clips->active >= 0;
    a->menu_open = true;
    if (cui_menu_item(ui, "Insert", .disabled = !selected || a->active < 0 || a->docs[a->active].doc.read_only))
        clips->action = CLIP_INSERT;
    if (cui_menu_item(ui, "Insert as New", .disabled = !selected)) clips->action = CLIP_INSERT_NEW;
    cui_menu_separator(ui);
    if (cui_menu_item(ui, "Edit", .disabled = !selected || !writable)) clips->action = CLIP_EDIT_ITEM;
    if (cui_menu_item(ui, "Add", .disabled = !writable)) clips->action = CLIP_ADD_ITEM;
    if (cui_menu_item(ui, "Remove", .disabled = !selected || !writable)) clips->action = CLIP_REMOVE_ITEM;
    if (cui_menu_item(ui, "Sort", .checked = clips->sorted, .disabled = !writable)) clips->action = CLIP_SORT;
    if (cui_menu_item(ui, "Reload", .disabled = !clips->loaded_path[0])) clips->action = CLIP_RELOAD;
    cui_menu_separator(ui);
    if (cui_menu_item(ui, "Float", .checked = a->side_floating)) clips->action = CLIP_FLOAT;
    if (cui_menu_item(ui, "Hide")) ec_app_post_command(EC_VIEW_CLIPTEXT_WINDOW);
    cui_submenu(ui, "Location") {
        if (cui_menu_item(ui, "Layout Options")) clips->action = CLIP_LOCATION;
    }
    if (clips->action != CLIP_NONE) {
        if (selected) clips->list.selected = row;
        cui_request_wakeup(ui, 0);
    }
}

void ec_cliptext_dialogs(cui_ctx *ui, ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    if (!clips->dialog) return;
    bool open = true, removing = clips->dialog == CLIP_REMOVE_ITEM;
    const char *title = removing ? "Remove Cliptext Item" : clips->dialog == CLIP_ADD_ITEM ? "Add Cliptext Item" : "Edit Cliptext Item";
    a->dialog_open = true;
    cui_push_id_int(ui, 71);
    cui_push_id_int(ui, (int)clips->dialog_id);
    cui_dialog(ui, title, &open) {
        if (removing) cui_input(ui, "cliptext item title", clips->title, clips->title_cap, .label = "Title", .read_only = true, .width = CUI_FILL);
        else {
            cui_input(ui, "cliptext item title", clips->title, clips->title_cap,
                      .label = "Title", .autofocus = true, .select_all = true, .width = CUI_FILL);
            cui_textarea(ui, "cliptext item body", clips->body, clips->body_cap,
                         .label = "Text body", .height = 150, .width = CUI_FILL);
        }
        if (clips->error[0]) cui_text(ui, clips->error, .color = CUI_COLOR_DANGER);
        bool valid = clips->title[strspn(clips->title, " \t")] && !strpbrk(clips->title, "\r\n");
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) open = false;
            if (cui_button(ui, removing ? "Remove" : "OK", .variant = CUI_BUTTON_PRIMARY, .disabled = !removing && !valid)) {
                clips->action = removing ? CLIP_DELETE_ITEM : CLIP_APPLY_ITEM;
                cui_request_wakeup(ui, 0);
            }
        }
    }
    cui_pop_id(ui);
    cui_pop_id(ui);
    if (!open) { clips->dialog = 0; clips->error[0] = 0; }
}

void ec_cliptext_panel(cui_ctx *ui, ec_app *a) {
    ec_cliptext *clips = &a->cliptext;
    if (cui_input(ui, "cliptext library path", clips->path, sizeof clips->path,
                  .label = "Library file", .size = CUI_SIZE_SM, .width = CUI_FILL) & CUI_SUBMITTED)
        clips->action = CLIP_LOAD;
    cui_row(ui, .gap = 4) {
        if (cui_button(ui, "Browse", .size = CUI_SIZE_SM)) clips->action = CLIP_BROWSE;
        if (cui_button(ui, "Reload", .size = CUI_SIZE_SM, .disabled = !clips->path[0])) clips->action = CLIP_LOAD;
        if (cui_button(ui, "Edit", .size = CUI_SIZE_SM, .disabled = !clips->loaded_path[0])) clips->action = CLIP_EDIT;
    }
    cui_row(ui, .gap = 4, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        const char *names[EC_CLIPTEXT_MAX_LIBRARIES + 1] = { "Examples" };
        for (int i = 0; i < clips->count; i++) names[i + 1] = ec_path_name(clips->libraries[i]);
        int selection = clips->initialized ? clips->switch_to + 1 : 0;
        clips->library_selector = cui_make_id(ui, "cliptext library");
        if (cui_select(ui, "cliptext library", names, clips->count + 1, &selection, .width = CUI_FILL)) {
            clips->switch_to = selection - 1;
            clips->action = CLIP_SWITCH;
        }
        cui_context_menu(ui, "cliptext library menu") {
            a->menu_open = true;
            if (cui_menu_item(ui, "New", .disabled = clips->count == EC_CLIPTEXT_MAX_LIBRARIES)) clips->action = CLIP_CREATE;
            if (cui_menu_item(ui, "Edit", .disabled = !clips->loaded_path[0])) clips->action = CLIP_EDIT;
            if (cui_menu_item(ui, "Save", .disabled = clips->active < 0)) clips->action = CLIP_SAVE;
        }
        if (cui_button(ui, "Remove", .size = CUI_SIZE_SM, .disabled = !clips->initialized || clips->switch_to < 0))
            clips->action = CLIP_REMOVE;
        if (cui_last_hovered(ui)) cui_tooltip(ui, "Remove this library from the list");
    }
    if (clips->error[0]) cui_text(ui, clips->error, .color = CUI_COLOR_DANGER);
    if (clips->library.title) cui_text(ui, clips->library.title);
    int first, last;
    cui_rect viewport = cui_get_rect(ui, cui_make_id(ui, "cliptext entries"));
    if (clips->reset_scroll) { cui_scroll_to(ui, "cliptext entries", 0); clips->reset_scroll = false; }
    ec_row_list_scroll(ui, &clips->list, "cliptext entries", viewport.h);
    bool right_click = cui_mouse_clicked(ui, CUI_MOUSE_RIGHT), left_click = cui_mouse_clicked(ui, CUI_MOUSE_LEFT);
    bool down = cui_mouse_down(ui, CUI_MOUSE_LEFT), dragging = ec_cliptext_drag_active(ui, a);
    bool from_editor = clips->drag_kind == EC_CLIP_DRAG_SELECTION;
    bool list_hit = false;
    if (!cui_window_focused(ui) || cui_key_pressed(ui, CUI_KEY_ESCAPE)) ec_cliptext_reset_drag(clips);
    else if (dragging) clips->dragging = true;
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL) {
        cui_canvas(ui, "cliptext list background", CUI_FILL, CUI_FILL, NULL, NULL, 0);
        bool background = cui_last_hovered(ui);
        list_hit = background;
        if (!right_click || background) {
            if (right_click && background) clips->menu_row = -1;
            cui_context_menu(ui, "cliptext entries menu") { ec_cliptext_list_menu(ui, a, clips->menu_row); }
        }
        cui_virtual_list_begin(ui, "cliptext entries", (int)clips->library.count, EC_LIST_ROW, CUI_FILL, &first, &last);
        for (int i = first; i < last; i++) {
            bool activate = ec_row_list_item(ui, &clips->list, i, clips->library.entries[i].name, NULL);
            if (activate && !dragging && !clips->drag_released) clips->action = CLIP_INSERT;
            if (!cui_last_hovered(ui)) continue;
            list_hit = true;
            if (right_click) {
                clips->menu_row = i;
                clips->list.selected = i;
                cui_context_menu(ui, "cliptext entries menu") { ec_cliptext_list_menu(ui, a, clips->menu_row); }
            } else if (left_click && down && !from_editor) {
                clips->drag_kind = EC_CLIP_DRAG_ITEM;
                clips->drag_row = i;
                clips->drag_start = cui_mouse_pos(ui);
            } else if (dragging && !from_editor && !down && clips->action == CLIP_NONE && clips->active >= 0 && !clips->sorted && i != clips->drag_row) {
                clips->move_to = i;
                clips->action = CLIP_MOVE;
            }
            if (!dragging && !a->menu_open) cui_tooltip(ui, clips->library.entries[i].body);
        }
        cui_virtual_list_end(ui);
    }
    if (from_editor && dragging) {
        cui_vec2 mouse = cui_mouse_pos(ui);
        /* CUI's hot item excludes clipped/covered rows even during a capture.
         * Restrict the background hit to the actual list viewport as well. */
        list_hit = list_hit && mouse.x >= viewport.x && mouse.x < viewport.x + viewport.w &&
                   mouse.y >= viewport.y && mouse.y < viewport.y + viewport.h;
        if (list_hit) {
            bool can_add = clips->active >= 0 && clips->loaded_path[0] && clips->action == CLIP_NONE &&
                           !a->menu_open && a->ask == EC_ASK_NONE && ec_cliptext_selection_current(a);
            if (down) cui_set_cursor(ui, can_add ? CUI_CURSOR_MOVE : CUI_CURSOR_NOT_ALLOWED);
            else if (can_add) clips->action = CLIP_ADD_SELECTION;
        }
    } else if (dragging && down) cui_set_cursor(ui, CUI_CURSOR_MOVE);
    if (clips->drag_kind != EC_CLIP_DRAG_NONE && !down) {
        clips->drag_released = true;
        if (dragging) clips->list.last_click = -1;
        cui_request_wakeup(ui, 0);
    }
    bool selected = ec_cliptext_item(clips, clips->list.selected);
    cui_row(ui, .gap = 4) {
        if (cui_button(ui, "Insert", .size = CUI_SIZE_SM, .disabled = !selected || a->active < 0 ||
                       a->docs[a->active].doc.read_only)) clips->action = CLIP_INSERT;
        if (cui_button(ui, "Insert as New", .size = CUI_SIZE_SM, .disabled = !selected)) clips->action = CLIP_INSERT_NEW;
    }
    if (clips->action != CLIP_NONE) cui_request_wakeup(ui, 0);
}
