/* Read-only spelling dictionaries. Open, query and free on the same thread. */
#ifndef EC_SPELL_DICT_H
#define EC_SPELL_DICT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ec_spell_options {
    /* The document scanner applies these five filters before looking up a word. */
    bool ignore_urls, ignore_caps, ignore_mixed, skip_html, latin_only, system;
    char language[2][512];
} ec_spell_options;

typedef struct ec_spell_dict ec_spell_dict;

/* System mode takes language tags (first defaults to en-US). Otherwise supply
 * one or two absolute UTF-8 paths, one word per line. Each configured source
 * must load. Errors are NUL-terminated when error and cap are supplied. */
ec_spell_dict *ec_spell_dict_open(const ec_spell_options *options, char *error, size_t cap);
void ec_spell_dict_free(ec_spell_dict *dict);
bool ec_spell_dict_has(ec_spell_dict *dict, const char *word);
/* Returns the number of UTF-8 strings written. Word lists fold ASCII case,
 * rank by edit distance (1 or 2) then byte order, and omit duplicates. */
int ec_spell_dict_suggest(ec_spell_dict *dict, const char *word, char out[8][128]);

#if defined(_WIN32) && defined(EC_SPELL_INTERNAL)
/* Private bridge to spell_win32.c. */
typedef struct ec_spell_native ec_spell_native;
ec_spell_native *ec_spell_native_open(const ec_spell_options *options, char *error, size_t cap);
void ec_spell_native_free(ec_spell_native *native);
bool ec_spell_native_has(ec_spell_native *native, const char *word);
int ec_spell_native_suggest(ec_spell_native *native, const char *word, char out[8][128]);
#endif

#ifdef __cplusplus
}
#endif
#endif
