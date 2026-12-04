/* ec_filetype: which documents get which syntax. A file type is a name, the
 * syntax file that goes with it, the file names it is picked for and what
 * Line Comment inserts. The syntax files are EditPlus .stx files: the ones
 * that come with the program are in assets/syntax, and a file of the same
 * name in the user's syntax directory (config/syntax) takes its place. */
#ifndef EC_FILETYPE_H
#define EC_FILETYPE_H

#include "core/ec_syntax.h"

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EC_FILE_TYPE_NAME_MAX 48
#define EC_FILE_TYPE_EXTS_MAX 192
#define EC_FILE_TYPE_STX_MAX 48
#define EC_FILE_TYPE_COMMENT_MAX 64
#define EC_FILE_TYPE_CUSTOM_MAX 17
#define EC_FILE_TYPE_MAX (15 + EC_FILE_TYPE_CUSTOM_MAX)
#define EC_FUNCTION_PATTERN_MAX 256

typedef struct ec_custom_file_type {
    char name[EC_FILE_TYPE_NAME_MAX];
    char exts[EC_FILE_TYPE_EXTS_MAX];
    char stx[EC_FILE_TYPE_STX_MAX];
    char host[EC_FILE_TYPE_STX_MAX];
    char comment[EC_FILE_TYPE_COMMENT_MAX];
} ec_custom_file_type;

typedef struct ec_file_type {
    const char *name;        /* as the Change File Type menu shows it */
    const char *stx;         /* the syntax file, without its directory and .stx; NULL: plain text */
    const char *host;        /* for an embedded script: the syntax of the text around it */
    const char *exts;        /* the file names it is picked for, ';' separated, without the dot */
    const char *comment;     /* what Line Comment inserts when the syntax names no line comment; NULL: none */
} ec_file_type;

const ec_file_type *ec_file_types(size_t *count);
/* the file type a file name calls for by its extension; -1 when none does */
int ec_file_type_of_name(const char *name);
/* the first type that uses a syntax file ("html": HTML, not XML) */
int ec_file_type_of_stx(const char *stx);
int ec_file_type_of_name_exact(const char *name);
size_t ec_file_types_custom_copy(ec_custom_file_type *out, size_t capacity);
bool ec_file_types_validate_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap);
/* Validates and atomically persists the custom types before replacing the live table. */
bool ec_file_types_set_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap);

/* Document > Tab/Indent has the settings of a file type: every document of
 * the type takes them with the type, and again when they are changed. They
 * last as long as the program runs; keeping them is Settings & Syntax' to do
 * (EditPlus writes them to the INI only from there). */
typedef struct ec_tab_indent {
    int tab_size;
    bool insert_spaces;        /* Tab puts blanks up to the next stop, not a tab character */
    bool auto_indent;
    char indent_open, indent_close, end_statement;   /* 0: none */
} ec_tab_indent;
/* The settings of the type; a type below 0 is Text. What comes back is good
 * until the settings are changed. */
const ec_tab_indent *ec_file_type_tab_indent(int type);
bool ec_file_type_set_tab_indent(int type, const ec_tab_indent *settings);

/* Where the syntax files are looked for, in this order: the EC_SYNTAX_DIR
 * variable when it is set, `config_dir`/syntax, `exe_dir`/assets/syntax. */
void ec_file_types_init(const char *config_dir, const char *exe_dir);
/* The syntax of a file type, loaded the first time it is asked for: NULL
 * when the type has none, or its file is missing or is not a syntax file. */
const ec_syntax *ec_file_type_syntax(int type);
const ec_syntax *ec_file_type_host(int type);
/* Forgets the syntax files that are loaded; the next use loads them again
 * (Document > File Type > Refresh STX/ACP). */
void ec_file_types_reload(void);

#ifdef __cplusplus
}
#endif
#endif
