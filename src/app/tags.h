#ifndef EC_APP_TAGS_H
#define EC_APP_TAGS_H

#include "app/workspace.h"
#include "core/ec_tags.h"
#include "core/ec_search.h"
#include <stdio.h>

enum { EC_TAG_CATEGORIES = 20, EC_TAG_FILES = 16 };

typedef struct ec_tag_category {
    char name[128];
    char files[EC_TAG_FILES][EC_PATH_MAX];
    int count, tool;
    int group;
    char command_name[256];
} ec_tag_category;

typedef struct ec_tag_config {
    ec_tag_category categories[EC_TAG_CATEGORIES];
    int count, active;
    bool include;
} ec_tag_config;

typedef struct ec_tag_hit {
    char *path, *record;
    ec_tag tag;
} ec_tag_hit;

typedef struct ec_tags {
    ec_tag_config *config, *draft;
    bool open;
    int dialog;
    unsigned generation;
    int row, file, naming, action, read_category;
    char name[128], error[256];
    ec_tag_hit *hits;
    int hit_count, selected;
    bool choosing, jump, reveal;
    unsigned choices;
} ec_tags;

void ec_tag_dialog_open(struct ec_app *a, int cmd);
void ec_tag_dialog_pending(struct ec_app *a);
void ec_tag_dialog(cui_ctx *ui, struct ec_app *a);
void ec_tags_init(struct ec_app *a);
void ec_tags_free(ec_tags *tags);
void ec_tags_read(ec_tags *tags, const char *key, const char *value);
void ec_tags_write(const ec_tags *tags, FILE *f);
bool ec_tags_commit(struct ec_app *a, ec_tag_config *draft, char *error, size_t cap);
void ec_tags_project(struct ec_app *a, const char *name);
bool ec_tags_command(struct ec_app *a, int cmd);
void ec_tags_pending(struct ec_app *a);
void ec_tags_dialog(cui_ctx *ui, struct ec_app *a);
bool ec_tags_words(struct ec_app *a, ec_search_word_fn add, void *user, bool quiet);

#endif
