/* ec_filetype: which documents get which syntax. A file type is a name, the
 * syntax file that goes with it, the file names it is picked for and what
 * Line Comment inserts. The syntax files are EditPlus .stx files: the ones
 * that come with the program are in assets/syntax, and a file of the same
 * name in the user's Syntax directory takes its place. */
#ifndef EC_FILETYPE_H
#define EC_FILETYPE_H

#include "core/ec_syntax.h"
#include "core/ec_view.h"

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EC_FILE_TYPE_NAME_MAX 48
#define EC_FILE_TYPE_EXTS_MAX 192
#define EC_FILE_TYPE_PATH_MAX 1024
#define EC_FILE_TYPE_STX_MAX EC_FILE_TYPE_PATH_MAX
#define EC_FILE_TYPE_COMMENT_MAX 64
#define EC_FILE_TYPE_GLOB_MAX 192
#define EC_FILE_TYPE_FIRST_LINE_REGEX_MAX 256
#define EC_FILE_TYPE_BUILTIN_MAX 15
#define EC_FILE_TYPE_CUSTOM_MAX 17
#define EC_FILE_TYPE_MAX (EC_FILE_TYPE_BUILTIN_MAX + EC_FILE_TYPE_CUSTOM_MAX)
#define EC_FILE_TYPE_EXT_LIST_CAP (EC_FILE_TYPE_MAX * EC_FILE_TYPE_EXTS_MAX)
#define EC_FUNCTION_PATTERN_MAX 256
#define EC_TYPE_MARKER_MAX 20
#define EC_TYPE_COLUMN_MAX 4096
#define EC_TYPE_SYNTAX_COLOR_COUNT (EC_TOKEN_NAMESPACE + 1)

typedef struct ec_custom_file_type {
    char name[EC_FILE_TYPE_NAME_MAX];
    char exts[EC_FILE_TYPE_EXTS_MAX];
    char stx[EC_FILE_TYPE_STX_MAX];
    char host[EC_FILE_TYPE_STX_MAX];
    char comment[EC_FILE_TYPE_COMMENT_MAX];
    char acp[EC_FILE_TYPE_PATH_MAX];
    char filename_glob[EC_FILE_TYPE_GLOB_MAX];
    char first_line_regex[EC_FILE_TYPE_FIRST_LINE_REGEX_MAX];
} ec_custom_file_type;

typedef struct ec_file_type {
    const char *name;        /* as the Change File Type menu shows it */
    const char *stx;         /* syntax file name or explicit path; NULL: plain text */
    const char *host;        /* for an embedded script: the syntax of the text around it */
    const char *exts;        /* the file names it is picked for, ';' separated, without the dot */
    const char *comment;     /* what Line Comment inserts when the syntax names no line comment; NULL: none */
    const char *acp;         /* configured auto completion file name or explicit path; NULL: none */
} ec_file_type;

const ec_file_type *ec_file_types(size_t *count);
/* Resolve a path by extension, then by matching its basename against a glob.
 * Detection also checks up to one decoded line (at most 4096 bytes) of a
 * supplied nonempty document when the path did not match. -1 means unmatched. */
int ec_file_type_of_name(const char *name);
int ec_file_type_detect(const char *name, const ec_doc *doc);
/* Type defaults; an unmatched type uses the Text profile. */
ec_enc ec_file_type_default_encoding(int type, ec_enc fallback);
bool ec_file_type_trim_on_save(int type);
/* Common Files extensions, separated by ';' and without dots or wildcards.
 * Returns the required byte count excluding NUL. If cap is insufficient, writes
 * an empty string. Use NULL and 0 to obtain the required size. */
size_t ec_file_types_common_filter(char *out, size_t cap);
/* Same format as the Common Files filter, for the visible opted-in types. */
size_t ec_file_types_explorer_extensions(char *out, size_t cap);
#ifdef _WIN32
/* Apply per-user Explorer registration from the real Windows Preferences UI. */
bool ec_file_types_apply_explorer(const char *extensions, char *error, size_t cap);
#endif
/* The first visible type that uses the given STX name or path. */
int ec_file_type_of_stx(const char *stx);
int ec_file_type_of_name_exact(const char *name);
enum { EC_FILE_TYPE_TEXT = 0, EC_FILE_TYPE_HTML = 5, EC_FILE_TYPE_GO = 13 };
/* Stable identities survive edits to a built-in type's name or position. */
int ec_file_type_builtin_id(int type);  /* -1 for custom or unmatched */
int ec_file_type_builtin_index(int builtin);  /* -1 if shadowed or unknown */
size_t ec_file_types_custom_copy(ec_custom_file_type *out, size_t capacity);
bool ec_file_types_validate_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap);
/* Validates and atomically persists the custom types before replacing the live table. */
bool ec_file_types_set_custom(const ec_custom_file_type *types, size_t count, char *err, size_t err_cap);

/* Document > Tab/Indent changes the live settings for a file type.
 * Settings & Syntax saves defaults for later launches. */
typedef struct ec_tab_indent {
    int tab_size;
    bool insert_spaces;        /* Tab puts blanks up to the next stop, not a tab character */
    bool auto_indent;
    char indent_open, indent_close, end_statement;   /* 0: none */
} ec_tab_indent;

typedef struct ec_type_syntax_color {
    uint32_t rgb;              /* 0xRRGGBB */
    bool enabled;
} ec_type_syntax_color;

enum { EC_TYPE_ENCODING_INHERIT = -1 };

typedef struct ec_type_options {
    ec_tab_indent indent;
    ec_wrap wrap_method;       /* EC_WRAP_WINDOW or EC_WRAP_COLUMN */
    bool wrap_on, wrap_save;
    int wrap_col;
    int markers[EC_TYPE_MARKER_MAX];   /* 1-based columns; 0 is unused */
    bool show_markers;
    ec_type_syntax_color colors[EC_TYPE_SYNTAX_COLOR_COUNT]; /* ec_token_kind */
    int default_encoding;      /* ec_enc or EC_TYPE_ENCODING_INHERIT */
    bool trim_trailing_spaces, common_files, associate_in_explorer;
} ec_type_options;

typedef struct ec_type_profile {
    ec_custom_file_type fields;
    ec_type_options options;
    int builtin;               /* stable built-in ID; -1 for a custom type */
} ec_type_profile;

typedef struct ec_type_profiles {
    ec_type_profile types[EC_FILE_TYPE_MAX];
    size_t count;
} ec_type_profiles;

void ec_type_profile_init(ec_type_profile *profile);
void ec_file_types_profiles_copy(ec_type_profiles *out);
bool ec_file_types_validate_profiles(const ec_type_profiles *profiles, char *err, size_t err_cap);
/* Publishes the complete draft atomically, then replaces the live profiles. */
bool ec_file_types_set_profiles(const ec_type_profiles *profiles, char *err, size_t err_cap);
const ec_type_options *ec_file_type_options(int type);

/* The settings of the type; a type below 0 is Text. What comes back is good
 * until the settings are changed. */
const ec_tab_indent *ec_file_type_tab_indent(int type);
bool ec_file_type_set_tab_indent(int type, const ec_tab_indent *settings);
/* Document > Column Marker changes the live settings of a file type in the
 * same way (Set Column Marker, Show Column Marker). The columns are 1-based,
 * as in ec_type_options; 0 is an unused marker. */
const int *ec_file_type_column_markers(int type, bool *show);
bool ec_file_type_set_column_markers(int type, const int *columns, bool show);

/* The default Syntax directory is config_dir/syntax. Bare resource names
 * search EC_SYNTAX_DIR, Syntax/MyFiles, Syntax, then exe_dir/assets/syntax.
 * Explicit absolute paths are opened directly. Relative paths containing a
 * directory are resolved from the active Syntax directory. */
void ec_file_types_init(const char *config_dir, const char *exe_dir);
void ec_file_types_init_paths(const char *config_dir, const char *syntax_dir, const char *exe_dir);
/* The syntax of a file type, loaded the first time it is asked for: NULL
 * when the type has none, or its file is missing or is not a syntax file. */
const ec_syntax *ec_file_type_syntax(int type);
const ec_syntax *ec_file_type_host(int type);
/* Decoded ACP text, valid until the resource cache is cleared. NULL means
 * unconfigured or unreadable. This accessor does not expand abbreviations. */
const char *ec_file_type_acp(int type, size_t *length);
/* Invalidate all resource caches and reload the configured STX/ACP files.
 * The caller must also invalidate its documents' lexical state. */
void ec_file_types_reload(void);

#ifdef __cplusplus
}
#endif
#endif
