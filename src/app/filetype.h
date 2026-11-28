/* ec_filetype: which documents get which syntax. A file type is a name, the
 * syntax file that goes with it, the file names it is picked for and what
 * Line Comment inserts. The syntax files are EditPlus .stx files: the ones
 * that come with the program are in assets/syntax, and a file of the same
 * name in the user's syntax directory (config/syntax) takes its place. */
#ifndef EC_FILETYPE_H
#define EC_FILETYPE_H

#include "core/ec_syntax.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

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
