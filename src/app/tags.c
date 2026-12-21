/* Ctags is a source of navigation data. Only Run Ctags invokes a user tool;
 * addresses from a tags file are never interpreted as commands. */
#include "app/app.h"
#include "app/tags.h"

#include <stdlib.h>
#include <string.h>

enum { TAG_HITS_MAX = 256, TAG_LINE_MAX = 65536, TAG_FILE_MAX = 64 * 1024 * 1024 };

static bool field(const char *s, size_t limit) {
    return s && *s && strlen(s) < limit && !strpbrk(s, "\t\r\n") && ec_utf8_valid(s, strlen(s));
}

static int category_index(const ec_tag_config *cfg, const char *name) {
    for (int i = 0; cfg && i < cfg->count; i++) if (!strcmp(cfg->categories[i].name, name)) return i;
    return -1;
}

static const ec_tag_category *active(const ec_tags *t) {
    const ec_tag_config *c = t->config;
    return c && c->active >= 0 && c->active < c->count ? &c->categories[c->active] : NULL;
}

void ec_tags_init(ec_app *a) {
    ec_tag_config *c = calloc(1, sizeof *c);
    if (!c) return;
    c->count = 1;
    strcpy(c->categories[0].name, "Default");
    c->categories[0].tool = -1;
    a->tags.config = c;
}

static void clear_hits(ec_tags *t) {
    for (int i = 0; i < t->hit_count; i++) {
        free(t->hits[i].path);
        free(t->hits[i].record);
    }
    free(t->hits);
    t->hits = NULL;
    t->hit_count = t->selected = 0;
    t->choosing = t->jump = false;
}

void ec_tags_free(ec_tags *t) {
    clear_hits(t);
    free(t->config);
    free(t->draft);
    memset(t, 0, sizeof *t);
}

bool ec_tags_commit(ec_app *a, ec_tag_config *draft, char *error, size_t cap) {
    if (!a->tags.config || !draft || draft->count < 1 || draft->count > EC_TAG_CATEGORIES ||
        draft->active < 0 || draft->active >= draft->count) return false;
    for (int i = 0; i < draft->count; i++) {
        const ec_tag_category *cat = &draft->categories[i];
        if (!field(cat->name, sizeof cat->name) || category_index(draft, cat->name) != i ||
            cat->count < 0 || cat->count > EC_TAG_FILES || cat->tool < -1 || cat->tool >= EC_TOOLS_PER_GROUP) {
            snprintf(error, cap, "Check the category name and command.");
            return false;
        }
        for (int k = 0; k < cat->count; k++) if (!field(cat->files[k], EC_PATH_MAX)) {
            snprintf(error, cap, "Check the tag file path.");
            return false;
        }
    }
    *a->tags.config = *draft;
    ec_app_statusf(a, "Tag category: %s", active(&a->tags)->name);
    return true;
}

void ec_tags_project(ec_app *a, const char *name) {
    if (!name || !*name) return;
    int index = category_index(a->tags.config, name);
    if (index >= 0) a->tags.config->active = index;
    else ec_app_statusf(a, "Unknown tag category: %s", name);
}

/* session.ini stores the category list in order. The command includes the
 * group, slot and label so switching tool groups cannot silently retarget it. */
void ec_tags_write(const ec_tags *t, FILE *f) {
    const ec_tag_config *c = t->config;
    if (!c) return;
    fprintf(f, "\n[ctags]\ninclude=%d\n", c->include ? 1 : 0);
    for (int i = 0; i < c->count; i++) {
        const ec_tag_category *cat = &c->categories[i];
        fprintf(f, "%s=%s\n", i ? "category" : "default", cat->name);
        for (int j = 0; j < cat->count; j++) fprintf(f, "file=%s\n", cat->files[j]);
        if (cat->tool >= 0 && field(cat->command_name, sizeof cat->command_name))
            fprintf(f, "command=%d\t%d\t%s\n", cat->group, cat->tool, cat->command_name);
    }
    fprintf(f, "active=%s\n", c->categories[c->active].name);
}

void ec_tags_read(ec_tags *t, const char *key, const char *value) {
    ec_tag_config *c = t->config;
    if (!c) return;
    if (!strcmp(key, "include")) { c->include = !strcmp(value, "1"); return; }
    if (!strcmp(key, "active")) {
        int i = category_index(c, value);
        if (i >= 0) c->active = i;
        return;
    }
    if (!strcmp(key, "default") || !strcmp(key, "category")) {
        t->read_category = -1;
        if (!field(value, sizeof c->categories[0].name)) return;
        if (!strcmp(key, "default")) c->count = c->active = 0;
        if (c->count >= EC_TAG_CATEGORIES || category_index(c, value) >= 0) return;
        t->read_category = c->count++;
        ec_tag_category *cat = &c->categories[t->read_category];
        memset(cat, 0, sizeof *cat);
        cat->tool = -1;
        strcpy(cat->name, value);
        return;
    }
    if (t->read_category < 0 || t->read_category >= c->count) return;
    ec_tag_category *cat = &c->categories[t->read_category];
    if (!strcmp(key, "file") && cat->count < EC_TAG_FILES && field(value, EC_PATH_MAX)) {
        strcpy(cat->files[cat->count++], value);
    } else if (!strcmp(key, "command")) {
        char *end;
        long group = strtol(value, &end, 10);
        if (end == value || *end != '\t' || group < 0 || group >= EC_TOOL_GROUPS) return;
        const char *slot = end + 1;
        long index = strtol(slot, &end, 10);
        if (end == slot || *end != '\t' || index < 0 || index >= EC_TOOLS_PER_GROUP || !field(end + 1, sizeof cat->command_name)) return;
        cat->group = (int)group;
        cat->tool = (int)index;
        strcpy(cat->command_name, end + 1);
    }
}

static bool absolute(const char *s) {
#ifdef _WIN32
    if (s[0] == '\\' || (s[0] && s[1] == ':')) return true;
#endif
    return s[0] == '/';
}

static char *tag_path(const char *folder, const char *path) {
    if (absolute(path)) return ec_path_join("", path);
    return folder ? ec_path_join(folder, path) : NULL;
}

/* Read only on request, never on a paint or a letter typed into the popup.
 * This also picks up a newly generated index without a separate refresh. */
typedef struct tag_scan {
    ec_tags *tags;
    ec_search_word_fn add;
    void *user;
    const char *name;
    int files, missing;
    bool limited;
} tag_scan;

static bool visit(tag_scan *scan, char *line, const char *folder) {
    if (!*line || !strncmp(line, "!_TAG_", 6)) return true;
    if (scan->name) {
        const char *tab = strchr(line, '\t');
        if (!tab) return true;
        size_t bytes = (size_t)(tab - line);
        if (!memchr(line, '\\', bytes) && (bytes != strlen(scan->name) || memcmp(line, scan->name, bytes))) return true;
    }
    ec_tag tag;
    if (scan->add) {
        if (!ec_tag_parse(line, &tag)) return true;
        return scan->add(tag.name, strlen(tag.name), scan->user);
    }
    ec_tags *t = scan->tags;
    if (t->hit_count >= TAG_HITS_MAX) { scan->limited = true; return true; }
    char *record = ec_path_join("", line);
    if (!record) return false;
    if (!ec_tag_parse(record, &tag) || strcmp(tag.name, scan->name)) { free(record); return true; }
    char *path = tag_path(folder, tag.file);
    if (!path) { free(record); return false; }
    for (int i = 0; i < t->hit_count; i++) {
        const ec_tag_hit *h = &t->hits[i];
        if (!strcmp(path, h->path) && h->tag.line == tag.line &&
            (!tag.pattern ? !h->tag.pattern : h->tag.pattern && !strcmp(h->tag.pattern, tag.pattern)) &&
            tag.bol == h->tag.bol && tag.eol == h->tag.eol && tag.backward == h->tag.backward) {
            free(path);
            free(record);
            return true;
        }
    }
    t->hits[t->hit_count++] = (ec_tag_hit){ path, record, tag };
    return true;
}

static bool scan_file(tag_scan *scan, const char *path) {
    ec_host_stamp stamp;
    if (!path || !ec_host_file_stamp(path, &stamp) || stamp.size > TAG_FILE_MAX) { scan->missing++; return true; }
    FILE *file = ec_host_open_read(path);
    if (!file) { scan->missing++; return true; }
    char *folder = ec_path_parent(path);
    char *data = malloc((size_t)stamp.size + 1);
    bool ok = data && folder;
    if (ok && fread(data, 1, (size_t)stamp.size, file) == stamp.size && !ferror(file) && fgetc(file) == EOF) {
        size_t len = (size_t)stamp.size;
        data[len] = 0;
        scan->files++;
        size_t at = len >= 3 && !memcmp(data, "\xef\xbb\xbf", 3) ? 3 : 0;
        while (at < len && ok && !scan->limited) {
            char *record = data + at;
            char *lf = memchr(record, '\n', len - at);
            size_t n = lf ? (size_t)(lf - record) : len - at;
            at += n + 1;
            if (n && record[n - 1] == '\r') n--;
            if (n > TAG_LINE_MAX || memchr(record, 0, n)) continue;
            record[n] = 0;
            ok = visit(scan, record, folder);
        }
    } else scan->missing++;
    free(data);
    free(folder);
    fclose(file);
    return ok;
}

static bool scan_category(ec_app *a, tag_scan *scan, bool quiet) {
    const ec_tag_category *cat = active(&a->tags);
    if (!cat) return false;
    char *base = ec_projects_directory(a);
    bool ok = true;
    if (cat->count) {
        for (int i = 0; ok && i < cat->count && !scan->limited; i++) {
            char *path = tag_path(base, cat->files[i]);
            ok = scan_file(scan, path);
            free(path);
        }
    } else if (a->tags.config->active == 0) {
        const ec_document *d = a->active >= 0 ? &a->docs[a->active] : NULL;
        char *full = d && d->doc.path && !d->remote ? ec_host_full_path(d->doc.path) : NULL;
        char *folder = full ? ec_path_parent(full) : NULL;
        char *path = folder ? ec_path_join(folder, "tags") : NULL;
        if (path) ok = scan_file(scan, path);
        const ec_project *project = ec_projects_active(a);
        if (ok && !scan->files && base && project && *project->base) {
            char *other = ec_path_join(base, "tags");
            ok = scan_file(scan, other);
            free(other);
        }
        free(full);
        free(folder);
        free(path);
    }
    free(base);
    if (!quiet && !ok) ec_app_statusf(a, "Out of memory reading tags.");
    else if (!quiet && !scan->files) ec_app_statusf(a, "No readable tag files. Use Search > Ctags > Configure Tag Files.");
    return ok && (quiet || scan->files > 0);
}

bool ec_tags_words(ec_app *a, ec_search_word_fn add, void *user, bool quiet) {
    tag_scan scan = { .tags = &a->tags, .add = add, .user = user };
    return scan_category(a, &scan, quiet);
}

static void jump_to_hit(ec_app *a, const ec_tag_hit *hit) {
    char *full = ec_host_full_path(hit->path);
    const char *path = full ? full : hit->path;
    int index = -1;
    for (int i = 0; i < a->count; i++) {
        const ec_document *d = &a->docs[i];
        if (d->doc.path && !d->remote && ec_host_filechange_same_path(d->doc.path, path)) { index = i; break; }
    }
    size_t pos = 0;
    if (index < 0) {
        ec_host_stamp stamp;
        if (!ec_host_file_stamp(path, &stamp) || !ec_app_open_at_tag(a, path, &hit->tag, &pos)) {
            ec_app_statusf(a, "Cannot locate the definition of %s in %s. Check the tag file.", hit->tag.name, path);
            free(full);
            return;
        }
        index = a->active;
    } else if (a->docs[index].hex || !ec_tag_locate(&a->docs[index].doc, &hit->tag, &pos)) {
        ec_app_statusf(a, "Cannot locate %s in the open text. Check the tag file and Hex Viewer.", hit->tag.name);
        free(full);
        return;
    }
    free(full);
    ec_app_activate(a, index);
    ec_view *v = &a->docs[index].view;
    ec_view_column_clear(v);
    ec_view_select(v, pos, pos);
    ec_folding_reveal(v);
    ec_view_center(v);
    a->editor_focus_request = true;
    ec_app_statusf(a, "Definition of %s at line %zu.", hit->tag.name, ec_view_caret_line(v) + 1);
}

static bool definition(ec_app *a) {
    ec_tags *t = &a->tags;
    ec_document *d = a->active >= 0 ? &a->docs[a->active] : NULL;
    if (!d || d->hex || a->print.preview) return false;
    size_t start, end;
    ec_view_sel(&d->view, &start, &end);
    if (start == end && !ec_view_word_at(&d->view, d->view.caret, &start, &end)) {
        ec_app_statusf(a, "Place the caret on a symbol or select its name.");
        return false;
    }
    if (end - start >= TAG_LINE_MAX) { ec_app_statusf(a, "Select a single symbol."); return false; }
    char *name = ec_doc_slice(&d->doc, start, end);
    if (!field(name, TAG_LINE_MAX) || strlen(name) != end - start) { free(name); return false; }
    clear_hits(t);
    t->hits = calloc(TAG_HITS_MAX, sizeof *t->hits);
    tag_scan scan = { .tags = t, .name = name };
    bool ok = t->hits && scan_category(a, &scan, false);
    if (ok && !t->hit_count) ec_app_statusf(a, "No definition found for %s.%s", name, scan.missing ? " Some tag files were unavailable." : "");
    free(name);
    if (!ok || !t->hit_count) { clear_hits(t); return false; }
    if (t->hit_count == 1) {
        jump_to_hit(a, t->hits);
        clear_hits(t);
    } else {
        t->choosing = t->reveal = true;
        t->choices++;
        if (scan.limited) ec_app_statusf(a, "Showing the first %d definitions.", TAG_HITS_MAX);
        else ec_app_statusf(a, "Choose one of %d definitions of %s.", t->hit_count, t->hits[0].tag.name);
    }
    return true;
}

bool ec_tags_command(ec_app *a, int cmd) {
    ec_tags *t = &a->tags;
    const ec_tag_category *cat = active(t);
    if (!cat || t->open || t->choosing || t->jump) return false;
    if (cmd == EC_SEARCH_CTAGS_DEFINITION) return definition(a);
    if (cmd == EC_SEARCH_CTAGS_RUN) {
        const char *label = ec_user_tools_label(a, cat->tool);
        if (!label || ec_user_tools_active_group(a) != cat->group || strcmp(label, cat->command_name)) {
            ec_app_statusf(a, "Choose a command in Configure Tag Files for the current User Tools group.");
            return false;
        }
        ec_user_tools_run(a, cat->tool);
        return true;
    }
    ec_tag_dialog_open(a, cmd);
    return true;
}

void ec_tags_pending(ec_app *a) {
    ec_tags *t = &a->tags;
    ec_tag_dialog_pending(a);
    if (t->jump && a->ask == EC_ASK_NONE && !a->workspace_session.reload) jump_to_hit(a, &t->hits[t->selected]);
    if (!t->choosing && t->hits) clear_hits(t);
}

void ec_tags_dialog(cui_ctx *ui, ec_app *a) {
    ec_tags *t = &a->tags;
    if (t->open) ec_tag_dialog(ui, a);
    if (!t->choosing) return;
    a->dialog_open = true;
    bool submit = false;
    cui_dialog(ui, "Go to Definition", &t->choosing, .width = 650) {
        cui_push_id_int(ui, (int)t->choices);
        cui_label(ui, t->hits[0].tag.name);
        int move = cui_key_pressed(ui, CUI_KEY_UP) ? -1 : cui_key_pressed(ui, CUI_KEY_DOWN) ? 1 : 0;
        if (cui_key_pressed(ui, CUI_KEY_HOME)) move = -t->selected;
        if (cui_key_pressed(ui, CUI_KEY_END)) move = t->hit_count - 1 - t->selected;
        if (move && t->selected + move >= 0 && t->selected + move < t->hit_count) {
            t->selected += move;
            t->reveal = true;
        }
        if (t->reveal) {
            cui_scroll_to(ui, "definitions", (float)t->selected * 50 - 100);
            t->reveal = false;
        }
        submit = cui_key_pressed(ui, CUI_KEY_ENTER);
        int first, last;
        cui_virtual_list_begin(ui, "definitions", t->hit_count, 50, CUI_PX(250), &first, &last);
        for (int i = first; i < last; i++) {
            const ec_tag_hit *hit = &t->hits[i];
            const ec_tag *tag = &hit->tag;
            char detail[160];
            if (tag->line) snprintf(detail, sizeof detail, "%s  Line %zu", tag->kind ? tag->kind : "", tag->line);
            else snprintf(detail, sizeof detail, "%s  %.110s", tag->kind ? tag->kind : "", tag->pattern ? tag->pattern : "");
            cui_push_id_int(ui, i);
            if (cui_list_item(ui, ec_path_name(hit->path), .subtitle = hit->path, .trailing = detail,
                              .selected = i == t->selected) && !submit && !move) t->selected = i;
            cui_pop_id(ui);
        }
        cui_virtual_list_end(ui);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) t->choosing = false;
            if (cui_button(ui, "Open", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (submit && t->choosing) { t->choosing = false; t->jump = true; }
    if (!t->choosing) cui_request_wakeup(ui, 0);
}
