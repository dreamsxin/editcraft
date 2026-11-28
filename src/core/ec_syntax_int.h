/* Shared by ec_syntax.c (the parser) and ec_syntax_lex.c (the lexer). */
#ifndef EC_SYNTAX_INT_H
#define EC_SYNTAX_INT_H

#include "core/ec_syntax.h"

char *ec__dupn(const char *s, size_t n);            /* malloc'd, NUL terminated; NULL when out of memory */
/* the keyword `text` (n bytes) in the table: NULL when it is none */
const ec_word *ec__lookup(const ec_syntax *s, const char *text, size_t n);

#endif
