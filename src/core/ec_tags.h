/* A single classic or extended ctags record. No Ex or regex execution. */
#ifndef EC_TAGS_H
#define EC_TAGS_H

#include "ec_doc.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ec_tag {
    char *name, *file, *pattern, *kind;
    size_t line;                /* one-based; zero means use pattern */
    bool bol, eol, backward;    /* literal pattern anchors and search direction */
} ec_tag;

/* Split one writable NUL-terminated UTF-8 record in place. All strings borrow
 * record; absent fields are NULL. False for pseudo-tags and invalid records. */
bool ec_tag_parse(char *record, ec_tag *out);

/* Use the line number if in range, otherwise search for the literal pattern.
 * Return the byte offset of the first name on that line, or its start if the
 * name is absent. On failure leave *pos unchanged. */
bool ec_tag_locate(const ec_doc *d, const ec_tag *tag, size_t *pos);

#ifdef __cplusplus
}
#endif
#endif
