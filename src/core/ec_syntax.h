/* ec_syntax: EditPlus syntax files (.stx) and the lexer built on them.
 * A syntax file is parsed once into an ec_syntax; the lexer then colours one
 * line at a time, carrying a small state across line breaks (an open block
 * comment, a string that runs on, a tag that is not closed yet).
 * ec_lex_cache remembers the state at the start of every line of a document,
 * so a window scrolled far down does not lex its way there every frame.
 * Pure C99: no CUI, no platform, no files (the caller hands over the text). */
#ifndef EC_SYNTAX_H
#define EC_SYNTAX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/ec_doc.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { EC_SYNTAX_GROUPS = 10 };      /* #KEYWORD may appear at most ten times */

typedef enum ec_token_kind {
    EC_TOKEN_KEYWORD = 0,            /* EC_TOKEN_KEYWORD + 0 .. 9: keyword group 1 .. 10 */
    EC_TOKEN_COMMENT = EC_SYNTAX_GROUPS,   /* line and block comments */
    EC_TOKEN_STRING,                 /* text in either quotation mark */
    EC_TOKEN_NUMBER,
    EC_TOKEN_MARKUP,                 /* the delimiters of an embedded script, prefix/suffix words */
    EC_TOKEN_NAMESPACE               /* a declared Go package name */
} ec_token_kind;

/* A highlighted span of one line, in bytes from the start of the line's text. */
typedef struct ec_token { size_t pos, len; ec_token_kind kind; } ec_token;

/* What the lexer carries from one line to the next. All zero is the state at
 * the start of a document that is not an embedded script. */
typedef struct ec_lex_state {
    unsigned char comment;           /* 0: none; 1 or 2: inside block comment 1 / 2 */
    unsigned char quote;             /* the quotation mark a string that ran on began with; 0: none */
    unsigned char script;            /* inside the embedded script (#HTML_EMBEDDED); always 1 otherwise */
    unsigned char context;           /* HTML: inside a tag. Go: expecting the package name */
    unsigned char hcomment, hquote, hcontext;   /* saved host state while inside the script */
    unsigned short depth;            /* how many nested block comments are open */
} ec_lex_state;

typedef struct ec_word { char *text; unsigned char group; } ec_word;

typedef enum ec_number_pattern { EC_NUMBER_PLAIN = 0, EC_NUMBER_CPP, EC_NUMBER_PAS, EC_NUMBER_ASM, EC_NUMBER_CSS } ec_number_pattern;
typedef enum ec_special { EC_SPECIAL_NONE = 0, EC_SPECIAL_HTML, EC_SPECIAL_GO } ec_special;

typedef struct ec_syntax {
    char *title;
    char *delimiters;                /* space and tab are always delimiters too */
    char quote1, quote2;
    bool continue_quote, closing_quote, autocomplete_quote;
    char *line_comment[2];
    bool line_comment_bol[2];        /* the string began with ^!: only at the start of the line */
    char *block_on[2], *block_off[2];
    bool nested;
    char escape;
    bool case_sensitive;
    char *prefix[5], *suffix[5];
    bool html_embedded;
    char *script_begin, *script_end;
    ec_number_pattern number_pattern;
    ec_special special;
    char *group_name[EC_SYNTAX_GROUPS];
    ec_word *words;                  /* every keyword, with its group */
    size_t nwords, cap;
    ec_word **table;                 /* the words again, hashed for lookup; NULL slots are free */
    size_t table_size;               /* a power of two, or 0 without words */
} ec_syntax;

/* A lexer: the syntax of the document and, for an HTML-embedded script, the
 * one for the text around the script (NULL leaves that text plain). */
typedef struct ec_lexer {
    const ec_syntax *syn;
    const ec_syntax *host;
} ec_lexer;

/* The state at the start of each line of one document. */
typedef struct ec_lex_cache {
    ec_lex_state *states;
    size_t cap, count;               /* states[0 .. count) are known */
    const ec_doc *doc;
    uint64_t seq;                    /* the document's edit_seq they were built against */
} ec_lex_cache;

void ec_syntax_init(ec_syntax *s);
/* Parses the text of a syntax file (UTF-8; CR, LF or CRLF line endings).
 * false when it has no #TITLE on its first line, or out of memory. Unknown
 * statements are passed over, as EditPlus does. */
bool ec_syntax_parse(ec_syntax *s, const char *text, size_t len, char *err, size_t err_cap);
void ec_syntax_free(ec_syntax *s);

/* What Format > Line Comment inserts: #LINECOMMENT, else #COMMENTON; NULL
 * when the syntax has no comments. */
const char *ec_syntax_comment_prefix(const ec_syntax *s);

ec_lex_state ec_lex_start(const ec_lexer *lx);

/* Lexes one line. `state` is the state at the start of the line and becomes
 * the state for the next one. Only highlighted text is reported, in order.
 * false when `out` held too few tokens: those that fit are still right, and
 * so is the state. */
bool ec_syntax_line(const ec_lexer *lx, const char *text, size_t len, ec_lex_state *state,
                    ec_token *out, size_t cap, size_t *count);

void ec_lex_cache_free(ec_lex_cache *c);
/* The state at the start of `line`. After an edit only the edited line and
 * the ones after it are lexed again. false when out of memory. */
bool ec_lex_state_at(const ec_lexer *lx, const ec_doc *doc, ec_lex_cache *c, size_t line, ec_lex_state *state);
/* At the caret, an open quotation requires #AUTOCOMPLETE_QUOTE=y in the
 * syntax active there. The stored state of subsequent lines is not affected. */
bool ec_syntax_can_complete(const ec_lexer *lx, const ec_doc *doc, ec_lex_cache *cache, size_t caret);

#ifdef __cplusplus
}
#endif
#endif
