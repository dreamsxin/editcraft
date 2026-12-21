/* ec_doc: the document model. A gap buffer of UTF-8 text, an index of line
 * starts, an undo stack and the document's attributes. The text on disk keeps
 * its own encoding and line endings; in memory it is always UTF-8 with the
 * file's original terminators (a file may mix them).
 *
 * Offsets are byte offsets into the text. Callers edit only at UTF-8
 * character boundaries (ec_view does). Pure C99: no CUI, no platform. */
#ifndef EC_DOC_H
#define EC_DOC_H

#include <stdbool.h>
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ec_eol { EC_EOL_CRLF = 0, EC_EOL_LF, EC_EOL_CR } ec_eol;
typedef enum ec_enc {
    EC_ENC_UTF8 = 0,      /* no BOM */
    EC_ENC_UTF8_BOM,
    EC_ENC_UTF16LE,       /* with BOM */
    EC_ENC_UTF16BE,       /* with BOM */
    EC_ENC_SYSTEM         /* the system code page, through the registered codec */
} ec_enc;

typedef struct ec_undo ec_undo;

/* A selection: the two ends of it in any order (equal when there is none). */
typedef struct ec_sel { size_t anchor, caret; } ec_sel;

typedef struct ec_doc {
    char *buf;            /* the gap buffer: cap = len + gap_len */
    size_t cap, len;
    size_t gap_pos;       /* text before the gap: buf[0 .. gap_pos) */
    size_t gap_len;       /* text after it: buf[gap_pos + gap_len .. cap) */
    size_t *lines;        /* start offset of each line; lines[0] is 0 */
    size_t nlines, line_cap;
    ec_eol eol;           /* what new lines use and what saving writes */
    ec_enc enc;
    bool modified;
    bool read_only;
    char *path;           /* UTF-8, or NULL for an untitled document */
    char *name;           /* the file name without its directory, or a title */
    int untitled_no;      /* 1 for the first untitled document, 0 for a file */
    ec_undo *undo;        /* created by the first edit or save point */
    ec_sel sel, step_sel; /* the selection as last reported, and the one the current step began with */
    bool sel_valid;       /* a selection has been reported */
    size_t *markers;      /* marked lines as byte offsets (the start of the line when marked), ascending; they follow their lines through edits and undo */
    size_t nmarkers, marker_cap;
    size_t *folds;        /* code folding: the lines whose block is collapsed, kept as the markers are */
    size_t nfold, fold_cap;
    size_t fold_seq;      /* counts changes to the folds: what is made from them is made again */
    uint64_t edit_seq;    /* counts changes to the text: edits, undo, redo, clear */
    size_t edit_line;     /* the line the last change began in: the lines before it are as they were */
} ec_doc;

/* Lifetime */
void ec_doc_init(ec_doc *d);
void ec_doc_free(ec_doc *d);
void ec_doc_clear(ec_doc *d);                 /* empty text, undo dropped, attributes kept */
bool ec_doc_set_text(ec_doc *d, const char *text, size_t len);   /* replaces everything, clears undo */
bool ec_doc_set_path(ec_doc *d, const char *path);               /* NULL makes it untitled */

/* Editing. Each call is one undo step unless it merges with the previous one
 * (see ec_doc_break_undo). false when read only or out of memory. */
bool ec_doc_insert(ec_doc *d, size_t pos, const char *text, size_t len);
bool ec_doc_delete(ec_doc *d, size_t pos, size_t len);
bool ec_doc_replace(ec_doc *d, size_t pos, size_t old_len, const char *text, size_t len);
/* Attach a new default line ending to the immediately preceding successful
 * conversion edit. Ordinary typing does not change the default on undo. */
void ec_doc_record_eol(ec_doc *d, ec_eol eol);
void ec_doc_break_undo(ec_doc *d);            /* the next edit starts a new undo step */
/* Several edits as one step: what is edited between the two calls is undone
 * together, and redone together. Calls may not nest. */
void ec_doc_begin_step(ec_doc *d);
void ec_doc_end_step(ec_doc *d);
bool ec_doc_can_undo(const ec_doc *d);
bool ec_doc_can_redo(const ec_doc *d);
/* Each undo step remembers the selection it began with and ended with, as
 * reported through ec_doc_set_selection: undo brings the first back and redo
 * the second. Without a reported selection the caret goes after the restored
 * text. `sel` may be NULL. */
void ec_doc_set_selection(ec_doc *d, size_t anchor, size_t caret);

/* ---- markers (bookmarks on lines) ----
 * A marker sits on a line and follows it through edits and undo. */
bool ec_doc_marker_toggle(ec_doc *d, size_t line);   /* true when it is set afterwards */
void ec_doc_marker_set(ec_doc *d, size_t line, bool on);
void ec_doc_markers_clear(ec_doc *d);
void ec_doc_markers_invert(ec_doc *d, size_t line_count);
bool ec_doc_marker_has(const ec_doc *d, size_t line);
bool ec_doc_marker_next(const ec_doc *d, size_t from, size_t *line);   /* the first after `from`; false when none */
bool ec_doc_marker_prev(const ec_doc *d, size_t from, size_t *line);   /* the last before `from` */
size_t ec_doc_marker_count(const ec_doc *d);
/* the marked lines, ascending, into `out` (at most cap; returns how many) */
size_t ec_doc_markers_get(const ec_doc *d, size_t *out, size_t cap);

/* ---- folds (code folding) ----
 * A fold sits on a line as a marker does, and follows it through edits and
 * undo. Which lines a fold hides is for ec_fold.c to say: the lines of the
 * block the folded line begins. */
bool ec_doc_fold_set(ec_doc *d, size_t line, bool on);   /* false when there was no room for one more */
bool ec_doc_fold_toggle(ec_doc *d, size_t line);         /* true when it is set afterwards; false also when there was no room */
void ec_doc_folds_clear(ec_doc *d);
bool ec_doc_fold_has(const ec_doc *d, size_t line);
size_t ec_doc_fold_count(const ec_doc *d);
/* the folded lines, ascending, into `out` (at most cap; returns how many) */
size_t ec_doc_folds_get(const ec_doc *d, size_t *out, size_t cap);
bool ec_doc_undo(ec_doc *d, ec_sel *sel);
bool ec_doc_redo(ec_doc *d, ec_sel *sel);
/* Undo/Redo to Last Save. Only a successful load or save establishes a
 * point; clear/set_text discard it. Invalidate it for unsaved recovery data
 * or an unconfirmed save, without changing the text, history or dirty flag.
 * can_to_saved is true when the command can move or clear the dirty flag
 * left by an ordinary undo/redo at the saved point. GONE means unavailable
 * (including read-only, lost history or incompatible format); no fallback
 * to the oldest remaining state. Only UNDONE/REDONE write `sel` (optional). */
typedef enum ec_saved { EC_SAVED_ALREADY = 0, EC_SAVED_UNDONE, EC_SAVED_REDONE, EC_SAVED_GONE } ec_saved;
void ec_doc_mark_saved(ec_doc *d);
void ec_doc_invalidate_saved(ec_doc *d);
bool ec_doc_can_to_saved(const ec_doc *d);
ec_saved ec_doc_to_saved(ec_doc *d, ec_sel *sel);

/* Reading. The text is not contiguous across the gap: use these, never buf. */
char ec_doc_char(const ec_doc *d, size_t pos);
bool ec_doc_view(const ec_doc *d, size_t a, size_t b, const char **out);   /* true when [a,b) is contiguous */
size_t ec_doc_copy(const ec_doc *d, size_t a, size_t b, char *dst, size_t cap);   /* returns the length of [a,b); writes at most cap-1 bytes and a NUL */
char *ec_doc_slice(const ec_doc *d, size_t a, size_t b);                     /* malloc'd, NUL terminated, or NULL */

/* UTF-8 movement within the document. */
size_t ec_doc_next(const ec_doc *d, size_t pos);
size_t ec_doc_prev(const ec_doc *d, size_t pos);
int ec_doc_decode(const ec_doc *d, size_t pos, uint32_t *cp);   /* bytes of the character at pos */

/* Lines. Line i runs from lines[i]; its terminator, when it has one, ends
 * where line i + 1 starts. */
size_t ec_doc_line_count(const ec_doc *d);
size_t ec_doc_line_start(const ec_doc *d, size_t line);
size_t ec_doc_line_end(const ec_doc *d, size_t line);            /* offset of the terminator, or len */
size_t ec_doc_line_of(const ec_doc *d, size_t pos);              /* the line containing pos */
int ec_doc_line_term(const ec_doc *d, size_t line);              /* 0, 1 or 2 bytes of terminator */
ec_eol ec_doc_detect_eol(const ec_doc *d);                       /* the first terminator's kind */

/* EOL helpers usable on any buffer. */
const char *ec_eol_name(ec_eol eol);
size_t ec_eol_len(ec_eol eol);
const char *ec_eol_bytes(ec_eol eol);
ec_eol ec_eol_at(const char *s, size_t len, size_t pos, int *term_len);   /* terminator at pos, or (ec_eol)-1 */

/* Files, in ec_doc_io.c. */
bool ec_doc_load(ec_doc *d, const char *path, char *err, size_t err_cap);
/* Reload As: the file read again as `enc`, whatever a byte order mark or a
 * guess would say (EC_ENC_SYSTEM: through the registered converter). The
 * document is not changed when the file cannot be read that way. */
bool ec_doc_load_as(ec_doc *d, const char *path, ec_enc enc, char *err, size_t err_cap);
/* Optional budgets for read-only consumers. Count logical lines without the
 * empty row after a final terminator. A rejected input leaves d untouched. */
typedef struct ec_load_limits {
    size_t file_bytes, text_bytes, lines;
} ec_load_limits;
bool ec_doc_load_limited(ec_doc *d, const char *path, ec_enc enc, const ec_load_limits *limits, char *err, size_t err_cap);
/* Save Copy As: `text` written to `path` in the document's encoding. The
 * document keeps its path, its name and its modified state. */
bool ec_doc_save_copy(ec_doc *d, const char *text, size_t len, const char *path, char *err, size_t err_cap);
bool ec_doc_save(ec_doc *d, const char *path, char *err, size_t err_cap);
/* The same, with other text in place of the document's (ec_view_wrap.c:
 * Save wrapped lines with CR/LF). The document is not changed, only marked saved. */
bool ec_doc_save_text(ec_doc *d, const char *text, size_t len, const char *path, char *err, size_t err_cap);
/* The bytes a file of `text` has in the document's encoding, byte order mark
 * included: what Save would write (Edit > Hex Viewer shows them). malloc'd;
 * NULL when the text cannot be written in this encoding on this system, or
 * out of memory. */
unsigned char *ec_doc_encode_text(const ec_doc *d, const char *text, size_t len, size_t *n);

/* The system code page codec (EC_ENC_SYSTEM). The core has none of its own;
 * the platform layer registers one at start-up. */
typedef bool (*ec_codec_fn)(const char *src, size_t len, char **out, size_t *out_len);
/* A host may open UTF-8 paths with its native API. NULL restores fopen. */
void ec_io_set_file_opener(FILE *(*open_file)(const char *path, const char *mode));
void ec_io_set_system_codec(ec_codec_fn to_utf8, ec_codec_fn from_utf8);
bool ec_io_has_system_codec(void);
/* The file encoding's bytes for one Unicode scalar, without a byte-order
 * mark. Zero means the character cannot be represented or fit in out. */
size_t ec_io_encode_character(ec_enc enc, uint32_t cp, unsigned char *out, size_t cap);

/* UTF-8 helpers for plain buffers. */
int ec_utf8_len(unsigned char lead);
size_t ec_utf8_next(const char *s, size_t len, size_t pos);
size_t ec_utf8_prev(const char *s, size_t pos);
int ec_utf8_decode(const char *s, size_t len, size_t pos, uint32_t *cp);
int ec_utf8_encode(char out[4], uint32_t cp);   /* bytes written */
int ec_char_width(uint32_t cp);                 /* columns on a fixed grid: 2 for the wide East Asian characters, 0 for combining marks, else 1 */
bool ec_utf8_valid(const char *s, size_t len);

#ifdef __cplusplus
}
#endif
#endif
