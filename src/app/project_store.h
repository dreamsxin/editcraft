/* EditCraft project files. UTF-8 without BOM, LF or CRLF, one record per
 * line in the order below. Text after the first '=' is literal, including
 * spaces, backslashes, ';' and '='. No controls, comments or extra records.
 *
 * [EditCraft Projects]
 * Version=1
 * Description=
 * Count=1
 * Active=0
 * [Project 0]
 * Name=Default
 * Base=
 * ShowTitle=0
 * AutoLoad=0
 * ToolGroup=-1
 * Items=2
 * File0=src/main.c
 * Dir1=third party
 *
 * Version 2 adds one mandatory TagCategory= record between ToolGroup and
 * Items in every section. Its value is a literal Ctags category name (empty
 * for none), even if not configured locally. Save v1 when all are empty.
 *
 * Project sections and File/Dir keys use consecutive zero-based indices.
 * Active is a project index. Flags are 0 or 1. Description and Base may
 * be empty. ToolGroup is -1 (none) or 0..9. Project names are unique ignoring
 * ASCII case. Paths within each project are unique by spelling, treating
 * ASCII case and slash direction as equivalent on Windows. This format is
 * independent of EditPlus and of the application session.
 */
#ifndef EC_PROJECT_STORE_H
#define EC_PROJECT_STORE_H

#include "app/workspace.h"

enum { EC_PROJECTS_MAX = 128, EC_PROJECT_ITEMS_MAX = 4096 };

typedef struct ec_project_item {
    char path[EC_PATH_MAX];
    bool dir;
} ec_project_item;

typedef struct ec_project {
    char name[128], base[EC_PATH_MAX];
    bool show_title, auto_load;
    int tool_group;
    char tag_category[128];            /* empty for no Ctags association */
    ec_project_item *items;
    int count;
} ec_project;

typedef struct ec_project_book {
    char path[EC_PATH_MAX], description[256];
    ec_project *projects;
    int count, active;
    struct ec_project_baseline *baseline;   /* private, owned by this book */
} ec_project_book;

/* Start with a zero-initialized book. Load and clone replace an initialized
 * destination only on success. Creation leaves the file absent until save.
 * Save is bound to the path and disk version established by load or save. */
bool ec_project_book_load(ec_project_book *book, const char *path, bool create, char *error, size_t cap);
bool ec_project_book_save(ec_project_book *book, char *error, size_t cap);
void ec_project_book_free(ec_project_book *book);
bool ec_project_book_clone(ec_project_book *dest, const ec_project_book *src);

/* Append without changing active. Pass -1 for an empty project or a project
 * index to copy its settings and items. Additions can move the arrays. */
bool ec_project_book_add(ec_project_book *book, const char *name, int copy_from);
bool ec_project_item_add(ec_project *project, const char *path, bool dir);

#endif
