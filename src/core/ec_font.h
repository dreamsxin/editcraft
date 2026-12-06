/* ec_font: what a font file says of itself. The editor's text can be drawn in
 * any font the system has (View > Screen Font > Set Font), but it is drawn on
 * a fixed grid, so the list to pick from shows the fonts whose characters all
 * have one width, under the names the fonts give themselves. TrueType,
 * OpenType and collections are read here from wherever the caller has the
 * bytes: nothing in this file opens files by path or draws. Pure C99. */
#ifndef EC_FONT_H
#define EC_FONT_H

#include <stdbool.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ec_font_info {
    char family[64];          /* the name the font gives its family, UTF-8 ("Consolas") */
    char style[32];           /* what it calls this face ("Regular", "Bold") */
    bool fixed_pitch;         /* the file says every character has one width */
} ec_font_info;

/* Reads `length` bytes of the font starting at `offset` into `buffer`: false
 * when there are not that many. Offsets and lengths are unsigned; nothing is
 * read outside the file through a reader that answers false. */
typedef bool (*ec_font_read_fn)(void *user, unsigned long long offset, void *buffer, size_t length);

/* How many faces the file holds: 0 when it is not a font file. */
int ec_font_face_count(ec_font_read_fn read, void *user);

/* The face `index` (0 for a file with one face): false when there is no such
 * face or the file is damaged. The names are the file's Windows ones, the
 * American first; a name the file does not give stays empty.
 * `fixed_pitch` is set when the file says every character has one width
 * (`post`, or the PANOSE digits of `OS/2`), and otherwise when its glyphs
 * measured from `hmtx` all take one width, or half of it and all of it (Latin
 * and CJK): both are on the grid the editor draws on. */
bool ec_font_info_read(ec_font_read_fn read, void *user, int index, ec_font_info *info);

/* The same through an open file, read from wherever in it it is positioned. */
int ec_font_face_count_file(FILE *f);
bool ec_font_info_read_file(FILE *f, int index, ec_font_info *info);

#ifdef __cplusplus
}
#endif
#endif
